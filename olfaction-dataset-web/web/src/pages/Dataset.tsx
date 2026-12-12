import { useCallback, useEffect, useMemo, useState } from 'react';
import { Link, useSearchParams } from 'react-router-dom';
import {
  Database, Filter, Loader2, RefreshCw, Search, SlidersHorizontal, Table2, X,
} from 'lucide-react';
import { SampleDrawer } from '../components/SampleDrawer';
import { Badge, Empty, ErrorNote, Panel, SectionHead } from '../components/ui';
import { apiGet } from '../lib/api';
import {
  CATEGORY_EN, CATEGORY_LABEL, ENV_LABEL, FRESHNESS_LABEL, FRESHNESS_TONE, QC_LABEL, QC_TONE,
  SPLIT_LABEL, SPLIT_TONE, fmtInt, fmtNum, fmtTime, middleCode,
} from '../lib/format';
import type { BatchList, FoodCategory, Sample, SampleList } from '../lib/types';

const CATEGORY_OPTIONS: { v: string; label: string }[] = [
  { v: '', label: '全部大类' },
  ...(['meat', 'fruit', 'vegetable', 'blank', 'mixed'] as FoodCategory[]).map((c) => ({ v: c, label: CATEGORY_LABEL[c] })),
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
  { v: '', label: '全部环境域' },
  { v: 'fridge_4c', label: '冰箱 4℃' },
  { v: 'room_25c', label: '室温 25℃' },
  { v: 'chamber', label: '恒温腔' },
  { v: 'mixed_odor', label: '混合气味' },
];

export function Dataset() {
  const [params, setParams] = useSearchParams();
  const [rows, setRows] = useState<Sample[]>([]);
  const [total, setTotal] = useState(0);
  const [page, setPage] = useState(1);
  const [pageSize] = useState(20);
  const [totalPages, setTotalPages] = useState(1);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);
  const [batches, setBatches] = useState<BatchList['items']>([]);
  const [activeId, setActiveId] = useState<number | null>(null);

  const [search, setSearch] = useState('');
  const [debounced, setDebounced] = useState('');

  const category = params.get('category') ?? '';
  const freshness = params.get('freshness_level') ?? '';
  const qc = params.get('qc_status') ?? '';
  const split = params.get('split') ?? '';
  const domain = params.get('env_domain') ?? '';
  const batchId = params.get('batch') ?? '';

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

  const load = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      const [list, b] = await Promise.all([
        apiGet<SampleList>('/samples', { ...filters, page, pageSize, sort: 'id_desc' }),
        apiGet<BatchList>('/batches'),
      ]);
      setRows(list.items);
      setTotal(list.total);
      setTotalPages(list.totalPages);
      setBatches(b.items);
    } catch (err) {
      setError((err as Error).message);
      setRows([]);
    } finally {
      setLoading(false);
    }
  }, [filters, page, pageSize]);

  useEffect(() => {
    void load();
  }, [load]);

  const resetAll = () => {
    setSearch('');
    setParams(new URLSearchParams(), { replace: true });
    setPage(1);
  };

  const activeFilterCount = [category, freshness, qc, split, domain, batchId].filter(Boolean).length + (debounced ? 1 : 0);

  return (
    <div className="mx-auto max-w-[1160px] px-5 pb-14 pt-8 sm:px-6">
      <SectionHead
        eyebrow="Dataset Workspace"
        title="数据集工作台"
        desc="按批次、大类、环境域与质检状态筛选真实采集样本；点击任意样本可在右侧查看多通道时序波形与预计算特征。"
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

      {/* 过滤条 */}
      <Panel className="mt-5" padded={false}>
        <div className="flex flex-wrap items-center gap-2 px-4 py-3">
          <div className="relative min-w-[180px] flex-1">
            <Search size={13} className="pointer-events-none absolute left-2.5 top-1/2 -translate-y-1/2 text-faint" />
            <input
              className="field pl-8"
              placeholder="搜索样本编码 / 批次编码 / 食物子类"
              value={search}
              onChange={(e) => setSearch(e.target.value)}
            />
          </div>
          <select className="field w-auto min-w-[114px] shrink-0" value={category} onChange={(e) => setParam('category', e.target.value)}>
            {CATEGORY_OPTIONS.map((o) => (
              <option key={o.v} value={o.v}>{o.label}</option>
            ))}
          </select>
          <select className="field w-auto min-w-[126px] shrink-0" value={freshness} onChange={(e) => setParam('freshness_level', e.target.value)}>
            {FRESH_OPTIONS.map((o) => (
              <option key={o.v} value={o.v}>{o.label}</option>
            ))}
          </select>
          <select className="field w-auto min-w-[126px] shrink-0" value={qc} onChange={(e) => setParam('qc_status', e.target.value)}>
            {QC_OPTIONS.map((o) => (
              <option key={o.v} value={o.v}>{o.label}</option>
            ))}
          </select>
          <select className="field w-auto min-w-[114px] shrink-0" value={split} onChange={(e) => setParam('split', e.target.value)}>
            {SPLIT_OPTIONS.map((o) => (
              <option key={o.v} value={o.v}>{o.label}</option>
            ))}
          </select>
          <select className="field w-auto min-w-[126px] shrink-0" value={domain} onChange={(e) => setParam('env_domain', e.target.value)}>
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

      <div className="mt-3 grid gap-3 lg:grid-cols-[262px_minmax(0,1fr)]">
        {/* 批次列表 */}
        <Panel padded={false} className="h-fit overflow-hidden lg:sticky lg:top-[76px]">
          <div className="flex items-center justify-between border-b border-line/[0.07] px-3.5 py-2.5">
            <div className="flex items-center gap-1.5 text-[11.5px] font-medium">
              <SlidersHorizontal size={12} className="text-emerald" /> 物理批次
            </div>
            <span className="tnum text-[10px] text-faint">{batches.length}</span>
          </div>
          <div className="max-h-[520px] overflow-y-auto">
            <button
              type="button"
              onClick={() => setParam('batch', '')}
              className={`flex w-full items-center justify-between gap-2 px-3.5 py-2 text-left transition ${
                batchId ? 'hover:bg-line/[0.04]' : 'bg-emerald/[0.07]'
              }`}
            >
              <span className="text-[11.5px]">全部批次</span>
              <span className="tnum text-[10px] text-faint">{batches.reduce((a, b) => a + b.sample_count, 0)}</span>
            </button>
            {batches.length === 0 ? (
              <div className="px-3.5 py-6 text-center text-[10.5px] leading-4 text-faint">
                尚无批次
                <br />
                在「版本与导出」中创建或导入
              </div>
            ) : (
              batches.map((b) => {
                const active = String(b.id) === batchId;
                return (
                  <button
                    key={b.id}
                    type="button"
                    onClick={() => setParam('batch', String(b.id))}
                    className={`block w-full border-t border-line/[0.05] px-3.5 py-2.5 text-left transition ${
                      active ? 'bg-emerald/[0.07]' : 'hover:bg-line/[0.04]'
                    }`}
                  >
                    <div className="flex items-center justify-between gap-2">
                      <span className="truncate text-[11.5px] font-medium">{b.food_sub_name ?? CATEGORY_LABEL[b.food_category]}</span>
                      <span className="tnum text-[10px] text-faint">{b.sample_count}</span>
                    </div>
                    <div className="mt-1 flex items-center gap-1.5">
                      <span className={`tnum text-[9.5px] ${active ? 'text-emerald' : 'text-faint'}`}>
                        {b.batch_code.split('-').slice(0, 2).join('-')}
                      </span>
                      <span className={`rounded px-1 text-[9px] ${SPLIT_TONE[b.dataset_split].split(' ')[0]}`}>
                        {SPLIT_LABEL[b.dataset_split]}
                      </span>
                    </div>
                  </button>
                );
              })
            )}
          </div>
        </Panel>

        {/* 样本表 */}
        <Panel padded={false} className="overflow-hidden">
          <div className="flex items-center justify-between gap-2 border-b border-line/[0.07] px-4 py-2.5">
            <div className="flex items-center gap-1.5 text-[11.5px] font-medium">
              <Table2 size={12} className="text-cyan" /> 样本列表
              {loading ? <Loader2 size={11} className="animate-spin text-faint" /> : null}
            </div>
            <div className="tnum text-[10px] text-faint">
              第 {page} / {totalPages} 页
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
              desc="数据库尚无匹配记录。请通过「版本与导出」页的上位机上传接口或 CSV / JSONL 导入创建首批真实样本。"
              action={
                <Link to="/export" className="btn btn-primary h-8 px-3 text-[11.5px]">
                  前往采集与导入
                </Link>
              }
            />
          ) : null}

          {rows.length > 0 ? (
            <div className="overflow-x-auto">
              <table className="w-full min-w-[820px] border-collapse">
                <thead>
                  <tr className="border-b border-line/[0.07]">
                    <th className="table-head px-4 py-2 text-left">样本编码</th>
                    <th className="table-head px-2 py-2 text-left">大类</th>
                    <th className="table-head px-2 py-2 text-left">新鲜度</th>
                    <th className="table-head px-2 py-2 text-left">质检</th>
                    <th className="table-head px-2 py-2 text-left">split</th>
                    <th className="table-head px-2 py-2 text-right">帧数</th>
                    <th className="table-head px-2 py-2 text-right">Rs 均值</th>
                    <th className="table-head px-2 py-2 text-right">CO₂ 均值</th>
                    <th className="table-head px-4 py-2 text-right">采集时间</th>
                  </tr>
                </thead>
                <tbody>
                  {rows.map((s) => (
                    <tr
                      key={s.id}
                      onClick={() => setActiveId(s.id)}
                      className="cursor-pointer border-b border-line/[0.045] transition hover:bg-line/[0.035]"
                    >
                      <td className="px-4 py-2">
                        <div className="max-w-[250px] truncate text-[11.5px] font-medium" title={s.sample_code}>
                          {middleCode(s.sample_code, 30)}
                        </div>
                        <div className="tnum truncate text-[9.5px] text-faint">{s.batch_code}</div>
                      </td>
                      <td className="px-2 py-2">
                        <span className="text-[11.5px]">{CATEGORY_LABEL[s.food_category]}</span>
                        <span className="ml-1 tnum text-[9px] text-faint">{CATEGORY_EN[s.food_category]}</span>
                      </td>
                      <td className="px-2 py-2">
                        <Badge className={FRESHNESS_TONE[s.freshness_level]}>{FRESHNESS_LABEL[s.freshness_level]}</Badge>
                      </td>
                      <td className="px-2 py-2">
                        <Badge className={QC_TONE[s.qc_status]} dot>{QC_LABEL[s.qc_status]}</Badge>
                      </td>
                      <td className="px-2 py-2">
                        <Badge className={SPLIT_TONE[s.dataset_split]}>{SPLIT_LABEL[s.dataset_split]}</Badge>
                      </td>
                      <td className="tnum px-2 py-2 text-right text-[11.5px]">{fmtInt(s.frame_count)}</td>
                      <td className="tnum px-2 py-2 text-right text-[11.5px] text-emerald">{fmtNum(s.gas_kohm_mean, 2)}</td>
                      <td className="tnum px-2 py-2 text-right text-[11.5px] text-cyan">{fmtNum(s.co2_ppm_mean, 1)}</td>
                      <td className="tnum px-4 py-2 text-right text-[10.5px] text-muted">{fmtTime(s.started_at, false)}</td>
                    </tr>
                  ))}
                </tbody>
              </table>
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
        <span>筛选参数同步在 URL，可直接分享给同组成员</span>
        <span className="tnum">env_domain 用于标注储存环境：{Object.values(ENV_LABEL).join(' / ')}</span>
      </div>

      <SampleDrawer sampleId={activeId} onClose={() => setActiveId(null)} onChanged={() => void load()} />
    </div>
  );
}
