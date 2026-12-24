import { Suspense, lazy, useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { createPortal } from 'react-dom';
import { Link, useSearchParams } from 'react-router-dom';
import {
  Apple, ArrowUpDown, Beef, CalendarDays, Camera, ChevronDown, ChevronRight, Database, FileText,
  Filter, Layers, LayoutGrid, Leaf, Loader2, PencilLine, Plus, RefreshCw, Save, Search, Table2,
  Thermometer, Trash2, Wind, X,
} from 'lucide-react';
import { Badge, Empty, ErrorNote, Panel, SectionHead } from '../components/ui';
import { IconCsvFile } from '../components/IconfontIcons';
import { useLiveRelay } from '../app/LiveRelayContext';
import { useToken } from '../app/TokenContext';
import { useToast } from '../app/ToastContext';
import { apiGet, apiSend } from '../lib/api';
import { clearAnalyticsCache } from '../lib/analyticsPrefetch';
import { peekDatasetFirstPage, rememberDatasetFirstPage } from '../lib/datasetPrefetch';
import {
  CATEGORY_LABEL, FRESHNESS_LABEL, FRESHNESS_TONE, QC_DOT, QC_LABEL, QC_TONE,
  SPLIT_LABEL, SPLIT_TONE, extractBatchCustomNote, extractSampleCsvFiles, extractSamplePhotos, fmtDate, fmtDateCn,
  fmtInt, fmtNum, fmtStorageHours, fmtTime, formatBatchEnv, formatHeaterProfile, isTmHeaterProfile,
  mergeBatchOriginNote, middleCode,
} from '../lib/format';
import type { Batch, BatchList, EnvDomain, FoodCategory, Sample, SampleList } from '../lib/types';

/**
 * 样本抽屉里带着 ECharts（约 1 MB）。如果静态 import，整条「数据集」路由 chunk 都会依赖
 * echarts——切 Tab 时必须等这 1 MB 下载并执行完才能渲染列表，就是一个明显的卡顿。
 * 这里改成按需加载：列表页只加载几十 KB 的自身代码，抽屉在悬停 / 点击某一行时才去取。
 */
const loadSampleDrawer = () => import('../components/SampleDrawer');
const SampleDrawer = lazy(() => loadSampleDrawer().then((m) => ({ default: m.SampleDrawer })));

/** 抽屉代码还没到时点开行的过渡态：通过 Portal 全屏渲染，绝不被 page-stage 裁切 */
function DrawerShellFallback({ onClose }: { onClose: () => void }) {
  return createPortal(
    <div className="fixed inset-0 z-[90] flex justify-end">
      <div className="absolute inset-0 bg-black/45 backdrop-blur-[4px]" onClick={onClose} />
      <aside className="relative flex h-full w-full max-w-[780px] animate-slide-in items-center justify-center border-l border-line/[0.1] bg-panel shadow-[0_24px_80px_-16px_rgba(0,0,0,0.45)]">
        <div className="flex items-center gap-2 text-[12.5px] text-muted">
          <Loader2 size={15} className="animate-spin text-emerald" /> 正在打开样本详情…
        </div>
      </aside>
    </div>,
    document.body,
  );
}

/** 食物大类极简中性图标容器 */
function CategoryIconBadge({ category, size = 12 }: { category: FoodCategory; size?: number }) {
  const map: Record<FoodCategory, JSX.Element> = {
    meat: <Beef size={size} />,
    fruit: <Apple size={size} />,
    vegetable: <Leaf size={size} />,
    blank: <Wind size={size} />,
    mixed: <Layers size={size} />,
  };
  return (
    <span className="inline-flex h-6 w-6 shrink-0 items-center justify-center rounded-lg border border-line/[0.08] bg-line/[0.03] text-muted">
      {map[category] ?? map.mixed}
    </span>
  );
}

const CATEGORY_ORDER: FoodCategory[] = ['fruit', 'meat', 'vegetable', 'blank', 'mixed'];

const SORT_OPTIONS = [
  { v: 'id_desc', label: '最新采集' },
  { v: 'started_asc', label: '最早采集' },
  { v: 'ratio_asc', label: '响应最强 (Rs/R0)' },
  { v: 'gas_asc', label: 'Rs 均值最低' },
];

const FRESH_OPTIONS = [
  { v: '', label: '全部新鲜度' },
  { v: 'fresh', label: '新鲜' },
  { v: 'sub_fresh', label: '次新鲜' },
  { v: 'spoiled', label: '腐败' },
  { v: 'na', label: '未标注' },
];

const QC_OPTIONS = [
  { v: '', label: '全部质检态' },
  { v: 'pending', label: '待审核' },
  { v: 'verified', label: '已通过' },
  { v: 'rejected', label: '已剔除' },
];

const SPLIT_OPTIONS = [
  { v: '', label: '全部 split' },
  { v: 'train', label: '训练集' },
  { v: 'val', label: '验证集' },
  { v: 'test', label: '测试集' },
  { v: 'unassigned', label: '未分配' },
];

const ENV_OPTIONS = [
  { v: '', label: '全部存储环境' },
  { v: 'fridge_4c', label: '冰箱存储' },
  { v: 'room_25c', label: '常温存储' },
];

type BatchModalProps = {
  open: boolean;
  onClose: () => void;
  onCreated: (created: Batch) => void;
};

/** 网页端快速新建物理批次弹窗（自动带入当前在线设备的实时温湿度） */
function CreateBatchModal({ open, onClose, onCreated }: BatchModalProps) {
  const { liveSensor } = useLiveRelay();
  const { ensureToken } = useToken();
  const toast = useToast();

  const [category, setCategory] = useState<FoodCategory>('fruit');
  const [subName, setSubName] = useState('');
  const [subCode, setSubCode] = useState('');
  const [envDomain, setEnvDomain] = useState<EnvDomain>('room_25c');
  const [useLiveEnv, setUseLiveEnv] = useState(true);
  const [customEnv, setCustomEnv] = useState('');
  const [container, setContainer] = useState('');
  const [note, setNote] = useState('');
  const [submitting, setSubmitting] = useState(false);

  const hasLive = liveSensor?.temp_c != null && liveSensor?.humidity_pct != null;
  const liveLabel = hasLive
    ? `实测 ${Number(liveSensor!.temp_c).toFixed(1)}℃ / ${Number(liveSensor!.humidity_pct).toFixed(1)}%RH`
    : '';

  useEffect(() => {
    if (!open) return;
    setUseLiveEnv(hasLive);
    setCustomEnv(hasLive ? liveLabel : '');
  }, [open, hasLive, liveLabel]);

  if (!open) return null;

  const submit = async (e: React.FormEvent) => {
    e.preventDefault();
    const ok = await ensureToken();
    if (!ok) return;
    setSubmitting(true);
    try {
      const envStr = (useLiveEnv && hasLive ? liveLabel : customEnv).trim();
      const numMatch = envStr.match(/(-?\d+(?:\.\d+)?)/);
      const parsedTemp = numMatch ? Number(numMatch[1]) : null;
      let resolvedDomain: EnvDomain = envDomain;
      if (useLiveEnv && hasLive && liveSensor?.temp_c != null) {
        resolvedDomain = liveSensor.temp_c <= 12 ? 'fridge_4c' : 'room_25c';
      }
      const noteParts: string[] = [];
      if (note.trim()) noteParts.push(note.trim());
      if (envStr) noteParts.push(`环境：${envStr}`);

      const res = await apiSend<{ ok: boolean; item: Batch }>('POST', '/batches', {
        food_category: category,
        food_sub_code: subCode.trim() || undefined,
        food_sub_name: subName.trim() || undefined,
        env_domain: resolvedDomain,
        storage_temp_target_c: parsedTemp !== null && Number.isFinite(parsedTemp) ? parsedTemp : undefined,
        container_type: container.trim() || undefined,
        origin_note: noteParts.join('；') || undefined,
      });
      clearAnalyticsCache();
      toast.success('已创建物理批次', res.item.batch_code);
      onCreated(res.item);
      onClose();
    } catch (err) {
      toast.error('创建批次失败', (err as Error).message);
    } finally {
      setSubmitting(false);
    }
  };

  return createPortal(
    <div className="fixed inset-0 z-[95] flex items-center justify-center p-4">
      <div className="absolute inset-0 bg-black/45 backdrop-blur-[4px]" onClick={onClose} />
      <form
        onSubmit={(e) => void submit(e)}
        className="card relative z-10 w-full max-w-[470px] space-y-3.5 p-5 shadow-[0_24px_80px_-16px_rgba(0,0,0,0.45)]"
      >
        <div className="flex items-center justify-between">
          <div>
            <h3 className="text-[14.5px] font-semibold text-ink">新建物理批次</h3>
            <p className="mt-0.5 text-[11px] text-muted">同一物理批次不会跨 train / val / test，防止数据泄露</p>
          </div>
          <button type="button" onClick={onClose} className="btn h-7 w-7 px-0" aria-label="关闭">
            <X size={14} />
          </button>
        </div>

        <div className="grid gap-3 sm:grid-cols-2">
          <label className="block space-y-1">
            <span className="label-xs">食物大类</span>
            <select
              className="field"
              value={category}
              onChange={(e) => setCategory(e.target.value as FoodCategory)}
            >
              {(['fruit', 'meat', 'vegetable', 'blank', 'mixed'] as FoodCategory[]).map((c) => (
                <option key={c} value={c}>{CATEGORY_LABEL[c]}</option>
              ))}
            </select>
          </label>
          <label className="block space-y-1">
            <span className="label-xs">存储环境</span>
            <select
              className="field"
              value={envDomain}
              onChange={(e) => setEnvDomain(e.target.value as EnvDomain)}
            >
              <option value="room_25c">常温存储</option>
              <option value="fridge_4c">冰箱存储</option>
            </select>
          </label>
        </div>

        <div className="grid gap-3 sm:grid-cols-2">
          <label className="block space-y-1">
            <span className="label-xs">子类名称（可选）</span>
            <input
              className="field"
              placeholder="如 香蕉 / 鲜猪肉 / 空气"
              value={subName}
              onChange={(e) => setSubName(e.target.value)}
            />
          </label>
          <label className="block space-y-1">
            <span className="label-xs">子类编码（可选）</span>
            <input
              className="field"
              placeholder="如 banana / pork / air"
              value={subCode}
              onChange={(e) => setSubCode(e.target.value)}
            />
          </label>
        </div>

        <div className="space-y-1.5 rounded-[10px] border border-line/[0.08] bg-line/[0.025] p-3">
          <div className="flex items-center justify-between gap-2">
            <span className="label-xs">实测 / 自定义环境温湿度</span>
            {hasLive ? (
              <label className="flex cursor-pointer items-center gap-1.5 text-[11px] text-emerald">
                <input
                  type="checkbox"
                  checked={useLiveEnv}
                  onChange={(e) => {
                    setUseLiveEnv(e.target.checked);
                    if (e.target.checked) setCustomEnv(liveLabel);
                  }}
                />
                自动使用在线实测
              </label>
            ) : (
              <span className="text-[10.5px] text-faint">设备未推送实时帧</span>
            )}
          </div>
          <input
            className="field"
            placeholder="如 实测 19.5℃ / 71.1%RH（留空则按环境域归类显示）"
            value={useLiveEnv && hasLive ? liveLabel : customEnv}
            onChange={(e) => {
              setUseLiveEnv(false);
              setCustomEnv(e.target.value);
            }}
          />
        </div>

        <div className="grid gap-3 sm:grid-cols-2">
          <label className="block space-y-1">
            <span className="label-xs">容器（可选）</span>
            <input
              className="field"
              placeholder="如 保鲜盒 / 敞口盘"
              value={container}
              onChange={(e) => setContainer(e.target.value)}
            />
          </label>
          <label className="block space-y-1">
            <span className="label-xs">备注（可选）</span>
            <input
              className="field"
              placeholder="来源、处理方式等"
              value={note}
              onChange={(e) => setNote(e.target.value)}
            />
          </label>
        </div>

        <div className="flex items-center justify-end gap-2 pt-1">
          <button type="button" className="btn h-8 px-3 text-[12px]" onClick={onClose}>
            取消
          </button>
          <button type="submit" className="btn btn-primary h-8 px-4 text-[12px]" disabled={submitting}>
            {submitting ? <Loader2 size={12} className="animate-spin" /> : <Plus size={13} />}
            创建批次
          </button>
        </div>
      </form>
    </div>,
    document.body,
  );
}

/** 编辑批次备注弹窗（自动保留批次原记录的环境温湿度标签） */
function EditBatchNoteModal({ batch, onClose, onSaved }: {
  batch: Batch | null;
  onClose: () => void;
  onSaved: () => void;
}) {
  const { ensureToken } = useToken();
  const toast = useToast();
  const [note, setNote] = useState('');
  const [saving, setSaving] = useState(false);

  useEffect(() => {
    if (batch) {
      setNote(extractBatchCustomNote(batch.origin_note));
    }
  }, [batch]);

  if (!batch) return null;

  const submit = async (e: React.FormEvent) => {
    e.preventDefault();
    const ok = await ensureToken();
    if (!ok) return;
    setSaving(true);
    try {
      const merged = mergeBatchOriginNote(batch.origin_note, note);
      await apiSend('PATCH', `/batches/${batch.id}`, { origin_note: merged });
      toast.success(note.trim() ? '批次备注已保存' : '批次备注已清空', batch.batch_code);
      onSaved();
      onClose();
    } catch (err) {
      toast.error('保存批次备注失败', (err as Error).message);
    } finally {
      setSaving(false);
    }
  };

  return createPortal(
    <div className="fixed inset-0 z-[95] flex items-center justify-center p-4">
      <div className="absolute inset-0 bg-black/45 backdrop-blur-[4px]" onClick={onClose} />
      <form
        onSubmit={(e) => void submit(e)}
        className="card relative z-10 w-full max-w-[440px] space-y-3.5 p-5 shadow-[0_24px_80px_-16px_rgba(0,0,0,0.45)]"
      >
        <div className="flex items-start justify-between gap-3">
          <div className="min-w-0">
            <h3 className="text-[14.5px] font-semibold text-ink">编辑批次备注</h3>
            <p className="tnum mt-0.5 truncate text-[11px] text-muted">
              {batch.food_sub_name || CATEGORY_LABEL[batch.food_category]} · {batch.batch_code}
            </p>
          </div>
          <button type="button" onClick={onClose} className="btn h-7 w-7 shrink-0 px-0" aria-label="关闭">
            <X size={14} />
          </button>
        </div>

        <label className="block space-y-1.5">
          <span className="label-xs">备注内容（实验环境温湿度信息会自动保留）</span>
          <textarea
            rows={3}
            maxLength={200}
            autoFocus
            value={note}
            onChange={(e) => setNote(e.target.value)}
            placeholder="填写食材来源、购入时间、处理方式、摆放环境等说明…"
            className="field min-h-[82px] w-full resize-y py-2 text-[12.5px] leading-5"
          />
        </label>

        <div className="flex items-center justify-between pt-0.5">
          <span className="tnum text-[10.5px] text-faint">{note.length} / 200</span>
          <div className="flex items-center gap-2">
            <button type="button" className="btn h-8 px-3 text-[12px]" onClick={onClose} disabled={saving}>
              取消
            </button>
            <button type="submit" className="btn btn-primary h-8 px-4 text-[12px]" disabled={saving}>
              {saving ? <Loader2 size={12} className="animate-spin" /> : <Save size={12} />}
              保存备注
            </button>
          </div>
        </div>
      </form>
    </div>,
    document.body,
  );
}

export function Dataset() {
  const [params, setParams] = useSearchParams();
  // 预取缓存只用于「无筛选的第 1 页」首帧：有新鲜缓存时直接带着数据渲染，不等请求；
  // 带任何筛选参数时不用缓存，免得先闪一眼全量数据。
  const [boot] = useState(() => {
    const filtered = ['category', 'freshness_level', 'qc_status', 'split', 'env_domain', 'batch', 'page']
      .some((k) => params.get(k));
    return filtered ? null : peekDatasetFirstPage();
  });
  const [rows, setRows] = useState<Sample[]>(() => boot?.list.items ?? []);
  const [total, setTotal] = useState(() => boot?.list.total ?? 0);
  const [page, setPage] = useState(1);
  const [pageSize] = useState(20);
  const [totalPages, setTotalPages] = useState(() => boot?.list.totalPages ?? 1);
  const [loading, setLoading] = useState(() => !boot);
  const [error, setError] = useState<string | null>(null);
  const [batches, setBatches] = useState<BatchList['items']>(() => boot?.batches ?? []);
  const [activeId, setActiveId] = useState<number | null>(() => {
    const sid = Number(params.get('sample'));
    return Number.isInteger(sid) && sid > 0 ? sid : null;
  });
  const [viewMode, setViewMode] = useState<'table' | 'cards'>('table');
  const [collapsedGroups, setCollapsedGroups] = useState<Record<string, boolean>>({});
  const [createBatchOpen, setCreateBatchOpen] = useState(false);
  const [editingNoteBatch, setEditingNoteBatch] = useState<Batch | null>(null);
  const [deletingBatchId, setDeletingBatchId] = useState<number | null>(null);
  const { ensureToken } = useToken();
  const toast = useToast();

  const [search, setSearch] = useState('');
  const [debounced, setDebounced] = useState('');

  const category = params.get('category') ?? '';
  const freshness = params.get('freshness_level') ?? '';
  const qc = params.get('qc_status') ?? '';
  const split = params.get('split') ?? '';
  const domain = params.get('env_domain') ?? '';
  const batchId = params.get('batch') ?? '';
  const sort = params.get('sort') || 'id_desc';

  useEffect(() => {
    const sid = Number(params.get('sample'));
    if (Number.isInteger(sid) && sid > 0) {
      void loadSampleDrawer();
      setActiveId(sid);
    }
  }, [params]);

  const setParam = useCallback(
    (key: string, value: string) => {
      const next = new URLSearchParams(params);
      if (value) next.set(key, value);
      else next.delete(key);
      if (key !== 'page') next.delete('page');
      setParams(next, { replace: true });
      setPage(1);
    },
    [params, setParams],
  );

  useEffect(() => {
    const t = window.setTimeout(() => setDebounced(search.trim()), 320);
    return () => window.clearTimeout(t);
  }, [search]);

  const filters = useMemo(
    () => ({
      q: debounced || undefined,
      category: category || undefined,
      freshness_level: freshness || undefined,
      qc_status: qc || undefined,
      split: split || undefined,
      env_domain: domain || undefined,
      batch_id: batchId || undefined,
    }),
    [debounced, category, freshness, qc, split, domain, batchId],
  );

  /** silent=true：数据已在屏幕上（预取缓存首帧），后台校验不显示 loading，避免转圈闪一下 */
  const load = useCallback(async (opts?: { silent?: boolean }) => {
    if (!opts?.silent) setLoading(true);
    setError(null);
    try {
      const [list, b] = await Promise.all([
        apiGet<SampleList>('/samples', { ...filters, page, pageSize, sort }),
        apiGet<BatchList>('/batches'),
      ]);
      setRows(list.items);
      setTotal(list.total);
      setTotalPages(list.totalPages);
      setBatches(b.items);
      // 默认首屏写入预取缓存：离开再回来能直接带数据渲染（随后仍会静默刷新）
      if (page === 1 && sort === 'id_desc' && !filters.q && !filters.category && !filters.freshness_level
          && !filters.qc_status && !filters.split && !filters.env_domain && !filters.batch_id) {
        rememberDatasetFirstPage(list, b.items);
      }
    } catch (err) {
      setError((err as Error).message);
      setRows([]);
    } finally {
      setLoading(false);
    }
  }, [filters, page, pageSize, sort]);

  // 带缓存首帧时，挂载后的第一次刷新用静默模式：列表已经可见，不再闪一下转圈
  const bootRevalidated = useRef(false);
  useEffect(() => {
    const silent = Boolean(boot) && !bootRevalidated.current;
    bootRevalidated.current = true;
    void load({ silent });
  }, [load, boot]);

  const deleteBatch = useCallback(
    async (b: Batch) => {
      const ok = await ensureToken();
      if (!ok) return;
      const msg =
        b.sample_count > 0
          ? `批次 ${b.batch_code} 下共有 ${b.sample_count} 条样本，确认级联删除该批次及其全部样本与帧数据？此操作不可恢复。`
          : `确认删除空批次 ${b.batch_code}？`;
      if (!window.confirm(msg)) return;
      setDeletingBatchId(b.id);
      try {
        await apiSend('DELETE', `/batches/${b.id}${b.sample_count > 0 ? '?force=true' : ''}`);
        clearAnalyticsCache();
        toast.success('批次已删除', b.batch_code);
        if (String(b.id) === batchId) {
          setParam('batch', '');
        }
        await load();
      } catch (err) {
        toast.error('删除批次失败', (err as Error).message);
      } finally {
        setDeletingBatchId(null);
      }
    },
    [batchId, ensureToken, load, setParam, toast],
  );

  const resetAll = () => {
    setSearch('');
    setParams(new URLSearchParams(), { replace: true });
    setPage(1);
  };

  const activeFilterCount = [category, freshness, qc, split, domain, batchId].filter(Boolean).length + (debounced ? 1 : 0);

  // 统计各大类的批次数与样本数，驱动顶部归类导航条与左侧分组
  const categoryStats = useMemo(() => {
    const map = new Map<FoodCategory, { batches: number; samples: number }>();
    for (const c of CATEGORY_ORDER) map.set(c, { batches: 0, samples: 0 });
    for (const b of batches) {
      const cur = map.get(b.food_category) ?? { batches: 0, samples: 0 };
      cur.batches += 1;
      cur.samples += b.sample_count;
      map.set(b.food_category, cur);
    }
    return map;
  }, [batches]);

  const totalBatchSamples = useMemo(
    () => batches.reduce((acc, b) => acc + b.sample_count, 0),
    [batches],
  );

  // 左侧批次按食物大类归类（顶部选了某大类时自动联动过滤）
  const groupedBatches = useMemo(() => {
    const visible = category ? batches.filter((b) => b.food_category === category) : batches;
    const groups: { category: FoodCategory; items: Batch[]; sampleCount: number }[] = [];
    for (const cat of CATEGORY_ORDER) {
      const items = visible.filter((b) => b.food_category === cat);
      if (items.length > 0) {
        groups.push({
          category: cat,
          items,
          sampleCount: items.reduce((a, b) => a + b.sample_count, 0),
        });
      }
    }
    return groups;
  }, [batches, category]);

  const closeDrawer = useCallback(() => {
    setActiveId(null);
    if (params.get('sample')) {
      const next = new URLSearchParams(params);
      next.delete('sample');
      setParams(next, { replace: true });
    }
  }, [params, setParams]);

  const openSample = useCallback((id: number) => {
    void loadSampleDrawer();
    setActiveId(id);
  }, []);

  return (
    <div className="mx-auto max-w-[1160px] px-5 pb-14 pt-8 sm:px-6">
      <SectionHead
        eyebrow="Dataset Workspace"
        title="数据集工作台"
        desc="按食物大类与物理批次归类管理真实采集样本；支持列表/卡片视图、响应强度排序，以及抽屉内直接编辑标注与连续翻阅。"
        right={
          <>
            <span className="chip h-7 text-[10.5px]">
              <Database size={10} /> 共 <span className="tnum">{fmtInt(total)}</span> 条
            </span>
            <button type="button" className="btn h-8 px-2.5 text-[11.5px]" onClick={() => void load()}>
              <RefreshCw size={12} className={loading ? 'animate-spin' : ''} /> 刷新
            </button>
          </>
        }
      />

      {/* 顶部大类归类条 + 细粒度筛选 */}
      <Panel className="mt-5" padded={false}>
        <div className="flex flex-wrap items-center gap-1.5 border-b border-line/[0.06] px-4 py-2.5">
          <button
            type="button"
            onClick={() => {
              const next = new URLSearchParams(params);
              next.delete('category');
              next.delete('batch');
              next.delete('page');
              setParams(next, { replace: true });
              setPage(1);
            }}
            className={`inline-flex h-7 items-center gap-1.5 rounded-full border px-3 text-[11.5px] font-medium transition ${
              !category
                ? 'border-ink bg-ink text-canvas'
                : 'border-transparent bg-transparent text-muted hover:bg-line/[0.05] hover:text-ink'
            }`}
          >
            全部
            <span className="tnum text-[10.5px] opacity-70">{totalBatchSamples}</span>
          </button>
          {CATEGORY_ORDER.map((cat) => {
            const st = categoryStats.get(cat) ?? { batches: 0, samples: 0 };
            const active = category === cat;
            return (
              <button
                key={cat}
                type="button"
                onClick={() => {
                  const next = new URLSearchParams(params);
                  if (active) next.delete('category');
                  else next.set('category', cat);
                  next.delete('batch');
                  next.delete('page');
                  setParams(next, { replace: true });
                  setPage(1);
                }}
                className={`inline-flex h-7 items-center gap-1.5 rounded-full border px-3 text-[11.5px] font-medium transition ${
                  active
                    ? 'border-ink bg-ink text-canvas'
                    : st.samples === 0 && st.batches === 0
                      ? 'border-transparent bg-transparent text-faint hover:bg-line/[0.04] hover:text-muted'
                      : 'border-transparent bg-transparent text-muted hover:bg-line/[0.05] hover:text-ink'
                }`}
              >
                {CATEGORY_LABEL[cat]}
                <span className="tnum text-[10.5px] opacity-70">{st.samples}</span>
              </button>
            );
          })}
        </div>

        <div className="flex flex-wrap items-center gap-2 px-4 py-2.5">
          <div className="relative min-w-[200px] flex-1">
            <Search size={13} className="pointer-events-none absolute left-2.5 top-1/2 -translate-y-1/2 text-faint" />
            <input
              className="field pl-8"
              placeholder="搜索食物名称 / 样本编码 / 批次 / 备注"
              value={search}
              onChange={(e) => setSearch(e.target.value)}
            />
          </div>
          <select className="field w-auto min-w-[116px] shrink-0" value={freshness} onChange={(e) => setParam('freshness_level', e.target.value)}>
            {FRESH_OPTIONS.map((o) => (
              <option key={o.v} value={o.v}>{o.label}</option>
            ))}
          </select>
          <select className="field w-auto min-w-[116px] shrink-0" value={qc} onChange={(e) => setParam('qc_status', e.target.value)}>
            {QC_OPTIONS.map((o) => (
              <option key={o.v} value={o.v}>{o.label}</option>
            ))}
          </select>
          <select className="field w-auto min-w-[108px] shrink-0" value={split} onChange={(e) => setParam('split', e.target.value)}>
            {SPLIT_OPTIONS.map((o) => (
              <option key={o.v} value={o.v}>{o.label}</option>
            ))}
          </select>
          <select className="field w-auto min-w-[118px] shrink-0" value={domain} onChange={(e) => setParam('env_domain', e.target.value)}>
            {ENV_OPTIONS.map((o) => (
              <option key={o.v} value={o.v}>{o.label}</option>
            ))}
          </select>
          {activeFilterCount > 0 ? (
            <button type="button" className="btn btn-ghost h-8 px-2 text-[11.5px]" onClick={resetAll}>
              <X size={12} /> 清空 {activeFilterCount}
            </button>
          ) : null}
        </div>
      </Panel>

      <div className="mt-3 grid gap-3 lg:grid-cols-[266px_minmax(0,1fr)]">
        {/* 左侧按食物大类分组归类的物理批次栏 */}
        <Panel padded={false} className="h-fit overflow-hidden lg:sticky lg:top-[76px]">
          <div className="flex items-center justify-between border-b border-line/[0.07] px-3.5 py-3">
            <div className="flex items-center gap-2 text-[12.5px] font-semibold text-ink">
              <Layers size={13} className="text-muted" />
              物理批次
              <span className="tnum text-[10.5px] font-normal text-faint">
                ({groupedBatches.reduce((a, g) => a + g.items.length, 0)})
              </span>
            </div>
            <button
              type="button"
              onClick={() => setCreateBatchOpen(true)}
              className="inline-flex items-center gap-1 rounded-lg border border-line/[0.12] bg-line/[0.03] px-2.5 py-1 text-[11px] font-medium text-ink/85 transition hover:border-line/[0.24] hover:bg-line/[0.06]"
            >
              <Plus size={12} /> 新建
            </button>
          </div>
          <div className="max-h-[560px] overflow-y-auto">
            <button
              type="button"
              onClick={() => setParam('batch', '')}
              className={`flex w-full items-center justify-between gap-2 px-3.5 py-2.5 text-left transition ${
                batchId ? 'text-muted hover:bg-line/[0.035] hover:text-ink' : 'bg-line/[0.06] font-medium text-ink'
              }`}
            >
              <span className="text-[12px]">{category ? `全部${CATEGORY_LABEL[category as FoodCategory]}批次` : '全部批次'}</span>
              <span className="chip tnum h-5 px-2 text-[10px]">
                {groupedBatches.reduce((a, g) => a + g.sampleCount, 0)}
              </span>
            </button>
            {groupedBatches.length === 0 ? (
              <div className="px-3.5 py-8 text-center text-[11px] leading-5 text-faint">
                {category ? `「${CATEGORY_LABEL[category as FoodCategory]}」下尚无批次` : '尚无批次'}
                <br />
                点击右上角「新建」或通过上位机创建
              </div>
            ) : (
              groupedBatches.map((grp) => {
                const collapsed = Boolean(collapsedGroups[grp.category]);
                return (
                  <div key={grp.category} className="border-t border-line/[0.06]">
                    <button
                      type="button"
                      onClick={() =>
                        setCollapsedGroups((prev) => ({ ...prev, [grp.category]: !prev[grp.category] }))
                      }
                      className="flex w-full items-center justify-between gap-2 bg-line/[0.025] px-3 py-1.5 text-left text-[10.5px] font-semibold text-muted transition hover:bg-line/[0.05] hover:text-ink"
                    >
                      <span className="inline-flex items-center gap-1.5">
                        <ChevronDown
                          size={11}
                          className={`transition-transform duration-150 ${collapsed ? '-rotate-90' : ''}`}
                        />
                        {CATEGORY_LABEL[grp.category]}
                        <span className="tnum font-normal text-faint">({grp.items.length}批)</span>
                      </span>
                      <span className="tnum font-normal text-faint">{grp.sampleCount} 条</span>
                    </button>

                    {!collapsed
                      ? grp.items.map((b) => {
                          const active = String(b.id) === batchId;
                          const envLabelText = formatBatchEnv(b);
                          const customNote = extractBatchCustomNote(b.origin_note);
                          return (
                            <div
                              key={b.id}
                              className={`group flex items-start gap-1 border-t border-line/[0.045] transition ${
                                active ? 'bg-line/[0.06]' : 'hover:bg-line/[0.03]'
                              }`}
                            >
                              <button
                                type="button"
                                onClick={() => setParam('batch', String(b.id))}
                                className="flex min-w-0 flex-1 items-start gap-2.5 px-3 py-2.5 text-left"
                              >
                                <CategoryIconBadge category={b.food_category} size={12} />
                                <div className="min-w-0 flex-1">
                                  <div className="flex items-center justify-between gap-1.5">
                                    <span className="truncate text-[12px] font-semibold text-ink">
                                      {b.food_sub_name || CATEGORY_LABEL[b.food_category]}
                                    </span>
                                    <span className="tnum shrink-0 text-[10.5px] text-faint">{b.sample_count} 条</span>
                                  </div>
                                  <div className="mt-1 flex items-center gap-1 truncate text-[10.5px] text-muted" title={envLabelText}>
                                    <Thermometer size={10} className="shrink-0 text-faint" />
                                    <span className="truncate">{envLabelText}</span>
                                  </div>
                                  {customNote ? (
                                    <div className="mt-0.5 flex items-center gap-1 truncate text-[10px] text-faint" title={`备注：${customNote}`}>
                                      <FileText size={9.5} className="shrink-0" />
                                      <span className="truncate">{customNote}</span>
                                    </div>
                                  ) : null}
                                  <div className="mt-1 flex items-center gap-1.5">
                                    <span className="inline-flex items-center gap-1 tnum text-[9.5px] text-faint" title={`创建于 ${fmtDateCn(b.created_at, true)}`}>
                                      <CalendarDays size={9.5} className="shrink-0 opacity-75" />
                                      {fmtDate(b.created_at)}
                                    </span>
                                    <span className="text-[9.5px] text-faint">
                                      {SPLIT_LABEL[b.dataset_split]}
                                    </span>
                                  </div>
                                </div>
                              </button>
                              <div className="mr-1.5 mt-2 flex shrink-0 flex-col gap-0.5 opacity-0 transition group-hover:opacity-100 focus-within:opacity-100">
                                <button
                                  type="button"
                                  title={customNote ? `编辑备注：${customNote}` : '添加批次备注'}
                                  aria-label={`编辑批次 ${b.batch_code} 备注`}
                                  onClick={(e) => {
                                    e.stopPropagation();
                                    setEditingNoteBatch(b);
                                  }}
                                  className="flex h-6 w-6 items-center justify-center rounded-md text-faint transition hover:bg-emerald/10 hover:text-emerald"
                                >
                                  <PencilLine size={11} />
                                </button>
                                <button
                                  type="button"
                                  title={`删除批次 ${b.batch_code}`}
                                  aria-label={`删除批次 ${b.batch_code}`}
                                  disabled={deletingBatchId === b.id}
                                  onClick={(e) => {
                                    e.stopPropagation();
                                    void deleteBatch(b);
                                  }}
                                  className="flex h-6 w-6 items-center justify-center rounded-md text-faint transition hover:bg-rose/10 hover:text-rose"
                                >
                                  {deletingBatchId === b.id ? (
                                    <Loader2 size={11} className="animate-spin" />
                                  ) : (
                                    <Trash2 size={11} />
                                  )}
                                </button>
                              </div>
                            </div>
                          );
                        })
                      : null}
                  </div>
                );
              })
            )}
          </div>
        </Panel>

        {/* 样本列表 / 档案卡片视图 */}
        <Panel padded={false} className="overflow-hidden">
          <div className="flex flex-wrap items-center justify-between gap-2 border-b border-line/[0.07] px-4 py-2.5">
            <div className="flex items-center gap-2 text-[12.5px] font-semibold text-ink">
              {viewMode === 'cards' ? <LayoutGrid size={13} className="text-muted" /> : <Table2 size={13} className="text-muted" />}
              样本档案
              <span className="tnum text-[11px] font-normal text-faint">第 {page} / {totalPages} 页</span>
              {loading ? <Loader2 size={12} className="animate-spin text-muted" /> : null}
            </div>
            <div className="flex items-center gap-2">
              <div className="inline-flex items-center gap-1 text-[11px] text-muted">
                <ArrowUpDown size={11} className="text-faint" />
                <select
                  aria-label="排序方式"
                  value={sort}
                  onChange={(e) => setParam('sort', e.target.value === 'id_desc' ? '' : e.target.value)}
                  className="rounded-lg border border-line/[0.1] bg-line/[0.03] px-2 py-1 text-[11px] text-ink outline-none focus:border-emerald/45"
                >
                  {SORT_OPTIONS.map((o) => (
                    <option key={o.v} value={o.v}>{o.label}</option>
                  ))}
                </select>
              </div>
              <div className="inline-flex rounded-lg border border-line/[0.1] bg-line/[0.03] p-0.5">
                <button
                  type="button"
                  onClick={() => setViewMode('table')}
                  title="列表视图"
                  className={`inline-flex h-6 items-center gap-1 rounded-md px-2 text-[11px] font-medium transition ${
                    viewMode === 'table' ? 'bg-panel text-ink shadow-sm' : 'text-muted hover:text-ink'
                  }`}
                >
                  <Table2 size={11} /> 列表
                </button>
                <button
                  type="button"
                  onClick={() => setViewMode('cards')}
                  title="档案卡片视图（带实拍图）"
                  className={`inline-flex h-6 items-center gap-1 rounded-md px-2 text-[11px] font-medium transition ${
                    viewMode === 'cards' ? 'bg-panel text-ink shadow-sm' : 'text-muted hover:text-ink'
                  }`}
                >
                  <LayoutGrid size={11} /> 卡片
                </button>
              </div>
            </div>
          </div>

          {error ? (
            <div className="p-4">
              <ErrorNote message={error} onRetry={() => void load()} />
            </div>
          ) : null}

          {!error && rows.length === 0 && !loading ? (
            <Empty
              title="没有符合条件的样本"
              desc="当前筛选条件下尚无匹配样本，可清空筛选条件或通过上位机录制上传新样本。"
              action={
                activeFilterCount > 0 ? (
                  <button type="button" onClick={resetAll} className="btn btn-primary h-8 px-3 text-[11.5px]">
                    清空筛选
                  </button>
                ) : (
                  <Link to="/export" className="btn btn-primary h-8 px-3 text-[11.5px]">
                    前往采集与导入
                  </Link>
                )
              }
            />
          ) : null}

          {rows.length > 0 && viewMode === 'table' ? (
            <div className="overflow-x-auto">
              <table className="w-full min-w-[820px] border-collapse">
                <thead>
                  <tr className="border-b border-line/[0.07]">
                    <th className="table-head px-4 py-2 text-left">样品与档案</th>
                    <th className="table-head px-2 py-2 text-left">新鲜度</th>
                    <th className="table-head px-2 py-2 text-left">质检</th>
                    <th className="table-head px-2 py-2 text-left">split</th>
                    <th className="table-head px-2 py-2 text-right">最低 Rs/R0</th>
                    <th className="table-head px-2 py-2 text-right">CO₂ 峰值</th>
                    <th className="table-head px-2 py-2 text-right">帧数</th>
                    <th className="table-head px-4 py-2 text-right">采集时间</th>
                  </tr>
                </thead>
                <tbody>
                  {rows.map((s) => {
                    const photos = extractSamplePhotos(s.extra_features_json);
                    const csvFiles = extractSampleCsvFiles(s.extra_features_json);
                    const storageTxt = fmtStorageHours(s.storage_hours);
                    const dropPct =
                      s.gas_ratio_min !== null && s.gas_ratio_min < 0.995
                        ? Math.round((1 - s.gas_ratio_min) * 100)
                        : null;
                    return (
                      <tr
                        key={s.id}
                        onClick={() => openSample(s.id)}
                        onMouseEnter={() => void loadSampleDrawer()}
                        className="group cursor-pointer border-b border-line/[0.045] transition hover:bg-line/[0.035]"
                      >
                        <td className="px-4 py-2.5">
                          <div className="flex items-start gap-2.5">
                            <CategoryIconBadge category={s.food_category} size={12} />
                            <div className="min-w-0">
                              <div className="flex flex-wrap items-center gap-1.5">
                                <span className="text-[12.5px] font-semibold text-ink">
                                  {s.food_sub_name || CATEGORY_LABEL[s.food_category]}
                                </span>
                                <span className="text-[10px] text-faint">{CATEGORY_LABEL[s.food_category]}</span>
                                {storageTxt ? (
                                  <span className="tnum rounded bg-line/[0.06] px-1.5 py-0.5 text-[10px] text-muted">
                                    存放 {storageTxt}
                                  </span>
                                ) : null}
                                {isTmHeaterProfile(s.heater_profile) ? (
                                  <span
                                    className="tnum rounded border border-line/[0.1] bg-line/[0.04] px-1.5 py-0.5 text-[10px] font-medium text-muted"
                                    title={formatHeaterProfile(s.heater_profile)}
                                  >
                                    {formatHeaterProfile(s.heater_profile, true)}
                                  </span>
                                ) : null}
                                {photos.length > 0 ? (
                                  <span
                                    className="inline-flex items-center gap-0.5 rounded border border-line/[0.09] bg-line/[0.03] px-1.5 py-0.5 text-[10px] text-muted"
                                    title={`已附 ${photos.length} 张实测照片`}
                                  >
                                    <Camera size={9.5} /> {photos.length}
                                  </span>
                                ) : null}
                                {csvFiles.length > 0 ? (
                                  <span
                                    className="inline-flex items-center gap-0.5 rounded border border-line/[0.09] bg-line/[0.03] px-1.5 py-0.5 text-[10px] text-muted"
                                    title={`已上传 ${csvFiles.length} 份原始 CSV`}
                                  >
                                    <IconCsvFile size={10} /> CSV
                                  </span>
                                ) : null}
                              </div>
                              <div className="tnum mt-0.5 max-w-[260px] truncate text-[10px] text-faint" title={s.sample_code}>
                                {middleCode(s.sample_code, 30)}
                              </div>
                              {s.note ? (
                                <div className="mt-0.5 flex max-w-[260px] items-center gap-1 truncate text-[10px] text-muted" title={`备注：${s.note}`}>
                                  <FileText size={9.5} className="shrink-0 opacity-70" />
                                  <span className="truncate">{s.note}</span>
                                </div>
                              ) : null}
                            </div>
                          </div>
                        </td>
                        <td className="px-2 py-2.5">
                          <Badge className={FRESHNESS_TONE[s.freshness_level]}>{FRESHNESS_LABEL[s.freshness_level]}</Badge>
                        </td>
                        <td className="px-2 py-2.5">
                          <Badge className={QC_TONE[s.qc_status]} dot dotClass={QC_DOT[s.qc_status]}>{QC_LABEL[s.qc_status]}</Badge>
                        </td>
                        <td className="px-2 py-2.5">
                          <Badge className={SPLIT_TONE[s.dataset_split]}>{SPLIT_LABEL[s.dataset_split]}</Badge>
                        </td>
                        <td className="tnum px-2 py-2.5 text-right">
                          <div className={`text-[11.5px] font-semibold ${s.gas_ratio_min !== null && s.gas_ratio_min < 0.75 ? 'text-emerald' : 'text-ink/85'}`}>
                            {s.gas_ratio_min !== null ? `${fmtNum(s.gas_ratio_min, 2)}×` : '--'}
                          </div>
                          <div className="text-[9.5px] text-faint">
                            {dropPct !== null && dropPct >= 5 ? `降 ${dropPct}%` : `Rs ${fmtNum(s.gas_kohm_mean, 1)}k`}
                          </div>
                        </td>
                        <td className="tnum px-2 py-2.5 text-right">
                          <div className="text-[11.5px] font-medium text-ink/90">
                            {fmtNum(s.co2_ppm_max ?? s.co2_ppm_mean, 0)}
                          </div>
                          <div className="text-[9.5px] text-faint">均 {fmtNum(s.co2_ppm_mean, 0)}</div>
                        </td>
                        <td className="tnum px-2 py-2.5 text-right text-[11px] text-muted">{fmtInt(s.frame_count)}</td>
                        <td className="tnum px-4 py-2.5 text-right text-[10.5px] text-muted" title={fmtDateCn(s.started_at, true)}>
                          <span className="inline-flex items-center gap-1.5">
                            <span className="flex flex-col items-end leading-[1.3]">
                              <span className="whitespace-nowrap text-[10.5px] font-medium text-ink/85">{fmtDate(s.started_at)}</span>
                              <span className="whitespace-nowrap text-[9.5px] text-faint">{fmtTime(s.started_at, false)}</span>
                            </span>
                            <ChevronRight size={12} className="text-faint opacity-50 transition group-hover:translate-x-0.5 group-hover:text-ink group-hover:opacity-100" />
                          </span>
                        </td>
                      </tr>
                    );
                  })}
                </tbody>
              </table>
            </div>
          ) : null}

          {rows.length > 0 && viewMode === 'cards' ? (
            <div className="grid gap-3 p-4 sm:grid-cols-2">
              {rows.map((s) => {
                const photos = extractSamplePhotos(s.extra_features_json);
                const cover = photos[0];
                const storageTxt = fmtStorageHours(s.storage_hours);
                const dropPct =
                  s.gas_ratio_min !== null && s.gas_ratio_min < 0.995
                    ? Math.round((1 - s.gas_ratio_min) * 100)
                    : null;
                return (
                  <button
                    key={s.id}
                    type="button"
                    onClick={() => openSample(s.id)}
                    onMouseEnter={() => void loadSampleDrawer()}
                    className="group flex flex-col overflow-hidden rounded-xl border border-line/[0.08] bg-canvas/45 text-left transition hover:border-emerald/40 hover:bg-line/[0.03]"
                  >
                    <div className="flex gap-3 p-3.5">
                      {cover ? (
                        <div className="relative h-[78px] w-[104px] shrink-0 overflow-hidden rounded-lg border border-line/[0.08] bg-panel">
                          <img
                            src={cover.url}
                            alt={s.food_sub_name || s.sample_code}
                            className="h-full w-full object-cover transition-transform duration-300 group-hover:scale-105"
                          />
                          {photos.length > 1 ? (
                            <span className="tnum absolute bottom-1 right-1 rounded bg-black/65 px-1.5 py-0.5 text-[9.5px] text-white">
                              +{photos.length - 1}
                            </span>
                          ) : null}
                        </div>
                      ) : (
                        <div className="flex h-[78px] w-[78px] shrink-0 flex-col items-center justify-center gap-1 rounded-lg border border-line/[0.07] bg-line/[0.025]">
                          <CategoryIconBadge category={s.food_category} size={15} />
                          <span className="text-[9.5px] text-faint">{CATEGORY_LABEL[s.food_category]}</span>
                        </div>
                      )}

                      <div className="min-w-0 flex-1">
                        <div className="flex items-center justify-between gap-2">
                          <div className="flex min-w-0 items-center gap-1.5">
                            <span className="truncate text-[13.5px] font-semibold text-ink">
                              {s.food_sub_name || CATEGORY_LABEL[s.food_category]}
                            </span>
                            {storageTxt ? (
                              <span className="tnum shrink-0 rounded bg-line/[0.06] px-1.5 py-0.5 text-[10px] text-muted">
                                {storageTxt}
                              </span>
                            ) : null}
                          </div>
                          <span className="tnum shrink-0 text-[10px] text-faint">#{s.id}</span>
                        </div>

                        <div className="mt-1.5 flex flex-wrap items-center gap-1">
                          <Badge className={FRESHNESS_TONE[s.freshness_level]}>{FRESHNESS_LABEL[s.freshness_level]}</Badge>
                          <Badge className={QC_TONE[s.qc_status]} dot dotClass={QC_DOT[s.qc_status]}>{QC_LABEL[s.qc_status]}</Badge>
                          <Badge className={SPLIT_TONE[s.dataset_split]}>{SPLIT_LABEL[s.dataset_split]}</Badge>
                          {isTmHeaterProfile(s.heater_profile) ? (
                            <Badge className="border-line/[0.1] bg-line/[0.04] text-muted">
                              {formatHeaterProfile(s.heater_profile, true)}
                            </Badge>
                          ) : null}
                        </div>

                        <div className="mt-2 flex items-center justify-between gap-2 text-[10px] text-faint">
                          <span className="tnum inline-flex items-center gap-1">
                            <CalendarDays size={10} /> {fmtDate(s.started_at)} {fmtTime(s.started_at, false)}
                          </span>
                          <span className="tnum">{fmtInt(s.frame_count)} 帧</span>
                        </div>
                      </div>
                    </div>

                    <div className="grid grid-cols-3 divide-x divide-line/[0.06] border-t border-line/[0.06] bg-line/[0.015] px-3 py-2 text-center">
                      <div>
                        <div className="text-[9.5px] text-faint">最低 Rs/R0</div>
                        <div className={`tnum text-[11.5px] font-semibold ${s.gas_ratio_min !== null && s.gas_ratio_min < 0.75 ? 'text-emerald' : 'text-ink/85'}`}>
                          {s.gas_ratio_min !== null ? `${fmtNum(s.gas_ratio_min, 2)}×` : '--'}
                          {dropPct !== null && dropPct >= 5 ? (
                            <span className="ml-0.5 text-[9.5px] font-normal text-muted">-{dropPct}%</span>
                          ) : null}
                        </div>
                      </div>
                      <div>
                        <div className="text-[9.5px] text-faint">CO₂ 峰值</div>
                        <div className="tnum text-[11.5px] font-semibold text-ink/90">
                          {fmtNum(s.co2_ppm_max ?? s.co2_ppm_mean, 0)} <span className="text-[9px] font-normal text-faint">ppm</span>
                        </div>
                      </div>
                      <div>
                        <div className="text-[9.5px] text-faint">温湿度</div>
                        <div className="tnum text-[11px] font-medium text-ink/85">
                          {fmtNum(s.temp_c_mean, 1)}° · {fmtNum(s.humidity_pct_mean, 0)}%
                        </div>
                      </div>
                    </div>

                    {s.note ? (
                      <div className="flex items-center gap-1.5 border-t border-line/[0.05] px-3.5 py-1.5 text-[10.5px] text-muted">
                        <FileText size={10} className="shrink-0 opacity-70" />
                        <span className="truncate">{s.note}</span>
                      </div>
                    ) : null}
                  </button>
                );
              })}
            </div>
          ) : null}

          <div className="flex items-center justify-between gap-2 border-t border-line/[0.07] px-4 py-2.5">
            <div className="flex items-center gap-1.5 text-[10px] text-faint">
              <Filter size={10} />
              每页 {pageSize} 条 · 共 {fmtInt(total)} 条
            </div>
            <div className="flex items-center gap-1.5">
              <button
                type="button"
                className="btn h-7 px-2 text-[11px]"
                disabled={page <= 1 || loading}
                onClick={() => setPage((p) => Math.max(1, p - 1))}
              >
                上一页
              </button>
              <button
                type="button"
                className="btn h-7 px-2 text-[11px]"
                disabled={page >= totalPages || loading}
                onClick={() => setPage((p) => Math.min(totalPages, p + 1))}
              >
                下一页
              </button>
            </div>
          </div>
        </Panel>
      </div>

      <div className="mt-4 flex flex-wrap items-center gap-x-4 gap-y-1 text-[10px] text-faint">
        <span>筛选与排序参数同步在 URL，可直接分享给同组成员</span>
        <span>抽屉内支持 ← / → 键盘翻阅样本、修改标注及拖入实测照片</span>
      </div>

      {activeId !== null ? (
        <Suspense fallback={<DrawerShellFallback onClose={closeDrawer} />}>
          <SampleDrawer
            sampleId={activeId}
            sampleIds={rows.map((r) => r.id)}
            batches={batches}
            onSelectSample={(id) => setActiveId(id)}
            onClose={closeDrawer}
            onChanged={() => void load()}
          />
        </Suspense>
      ) : null}

      <CreateBatchModal
        open={createBatchOpen}
        onClose={() => setCreateBatchOpen(false)}
        onCreated={(created) => {
          setParam('batch', String(created.id));
          void load();
        }}
      />

      <EditBatchNoteModal
        batch={editingNoteBatch}
        onClose={() => setEditingNoteBatch(null)}
        onSaved={() => void load()}
      />
    </div>
  );
}
