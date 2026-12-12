import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  Check, Clipboard, Download, FileJson, FileSpreadsheet, FlaskConical, Loader2, Lock,
  Package, RefreshCw, ShieldCheck, Split, Terminal, UploadCloud, X,
} from 'lucide-react';
import { Badge, Empty, ErrorNote, KeyValue, Panel, SectionHead } from '../components/ui';
import { useToken } from '../app/TokenContext';
import { useToast } from '../app/ToastContext';
import {
  apiGet, apiSend, downloadUrl, getToken, ping, triggerDownload,
} from '../lib/api';
import { CATEGORY_LABEL, FRESHNESS_LABEL, SPLIT_LABEL, fmtInt, fmtNum, fmtTime } from '../lib/format';
import type {
  AutoSplitResult, Batch, BatchList, DatasetVersion, FoodCategory, UploadResult,
} from '../lib/types';

type Manifest = {
  ok: boolean;
  totalSamples: number;
  totalFrames: number;
  byCategory: Record<string, number>;
  bySplit: Record<string, number>;
};

const CATEGORY_OPTIONS: { v: string; label: string }[] = [
  { v: '', label: '全部大类' },
  ...(['meat', 'fruit', 'vegetable', 'blank', 'mixed'] as FoodCategory[]).map((c) => ({ v: c, label: CATEGORY_LABEL[c] })),
];

const FILTER_OPTIONS = [
  { v: '', label: '全部样本' },
  { v: 'verified', label: '仅已核验' },
  { v: 'pending', label: '仅待审核' },
];

function Code({ code, label }: { code: string; label?: string }) {
  const toast = useToast();
  const copy = async () => {
    try {
      await navigator.clipboard.writeText(code);
      toast.success('已复制到剪贴板');
    } catch {
      toast.error('复制失败', '浏览器拒绝了剪贴板访问，请手动选择复制');
    }
  };
  return (
    <div className="group relative min-w-0 overflow-hidden rounded-[10px] border border-line/[0.09] bg-canvas/60">
      <div className="flex items-center justify-between border-b border-line/[0.07] px-3 py-1.5">
        <span className="tnum text-[9.5px] tracking-[0.08em] text-faint">{label ?? 'code'}</span>
        <button type="button" className="text-faint transition hover:text-ink" onClick={() => void copy()}>
          <Clipboard size={11} />
        </button>
      </div>
      <pre className="max-w-full overflow-x-auto px-3 py-2.5 text-[11px] leading-5 text-muted">
        <code className="font-mono whitespace-pre">{code}</code>
      </pre>
    </div>
  );
}

export function ExportPage() {
  const { ensureToken, hasToken, token } = useToken();
  const toast = useToast();
  const [batches, setBatches] = useState<Batch[]>([]);
  const [versions, setVersions] = useState<DatasetVersion[]>([]);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);
  const [busy, setBusy] = useState<string | null>(null);

  // 切分
  const [seed, setSeed] = useState('');
  const [splitResult, setSplitResult] = useState<AutoSplitResult | null>(null);

  // 版本冻结
  const [versionTag, setVersionTag] = useState('');
  const [versionDesc, setVersionDesc] = useState('');
  const [versionQc, setVersionQc] = useState('verified');
  const [lastFrozen, setLastFrozen] = useState<DatasetVersion | null>(null);

  // 导出筛选
  const [exportQc, setExportQc] = useState('verified');
  const [exportSplit, setExportSplit] = useState('');
  const [exportCategory, setExportCategory] = useState('');
  const [manifest, setManifest] = useState<Manifest | null>(null);

  // 导入
  const [mode, setMode] = useState<'upload' | 'import'>('import');
  const [file, setFile] = useState<File | null>(null);
  const [dragging, setDragging] = useState(false);
  const [targetBatch, setTargetBatch] = useState<string>('');
  const [newBatch, setNewBatch] = useState(false);
  const [batchForm, setBatchForm] = useState({
    food_category: 'meat', food_sub_code: '', food_sub_name: '', env_domain: 'fridge_4c',
  });
  const [labels, setLabels] = useState({
    freshness_level: 'fresh', edibility: 'edible', storage_hours: '', sensory_score: '', note: '',
  });
  const [importResult, setImportResult] = useState<UploadResult | null>(null);
  const fileInput = useRef<HTMLInputElement | null>(null);

  const [pingInfo, setPingInfo] = useState<{ ok: boolean; dbReady: boolean; authOk: boolean; authRequired: boolean; totalSamples: number | null } | null>(null);

  const load = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      const [b, v] = await Promise.all([
        apiGet<BatchList>('/batches'),
        apiGet<{ ok: boolean; items: DatasetVersion[] }>('/versions'),
      ]);
      setBatches(b.items);
      setVersions(v.items);
    } catch (err) {
      setError((err as Error).message);
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  const exportFilters = useMemo(
    () => ({
      qc_status: exportQc || undefined,
      split: exportSplit || undefined,
      category: exportCategory || undefined,
    }),
    [exportQc, exportSplit, exportCategory],
  );

  useEffect(() => {
    let alive = true;
    apiGet<Manifest>('/export/dataset-manifest.json', exportFilters)
      .then((m) => { if (alive) setManifest(m); })
      .catch(() => { if (alive) setManifest(null); });
    return () => { alive = false; };
  }, [exportFilters]);

  const doSplit = useCallback(async () => {
    const ok = await ensureToken();
    if (!ok) return;
    setBusy('split');
    try {
      const body: Record<string, unknown> = { train: 0.7, val: 0.15, test: 0.15 };
      if (seed.trim()) body.seed = Number(seed.trim());
      const res = await apiSend<AutoSplitResult>('POST', '/batches/auto-split', body);
      setSplitResult(res);
      toast.success('切分完成', `更新 ${res.updated} 个批次 · seed=${res.seed}`);
      await load();
    } catch (err) {
      toast.error('切分失败', (err as Error).message);
    } finally {
      setBusy(null);
    }
  }, [ensureToken, seed, load, toast]);

  const doFreeze = useCallback(async () => {
    const ok = await ensureToken();
    if (!ok) return;
    setBusy('freeze');
    try {
      const res = await apiSend<{ ok: boolean; item: DatasetVersion }>('POST', '/versions', {
        version_tag: versionTag.trim() || undefined,
        description: versionDesc.trim() || undefined,
        qc_status: versionQc || undefined,
      });
      setLastFrozen(res.item);
      setVersionTag('');
      setVersionDesc('');
      toast.success('版本已冻结', `${res.item.version_tag} · ${res.item.total_samples} 条样本`);
      await load();
    } catch (err) {
      toast.error('冻结失败', (err as Error).message);
    } finally {
      setBusy(null);
    }
  }, [ensureToken, versionTag, versionDesc, versionQc, load, toast]);

  const doPing = useCallback(async () => {
    try {
      const res = await ping();
      setPingInfo(res);
      if (res.authOk) toast.success('连通性与令牌均正常');
      else if (res.authRequired) toast.info('网络与数据库正常，但令牌无效或未填写');
    } catch (err) {
      toast.error('连通性检查失败', (err as Error).message);
    }
  }, [toast]);

  const onFile = (f: File | null) => {
    setFile(f);
    setImportResult(null);
  };

  const doImport = useCallback(async () => {
    if (!file) {
      toast.error('请先选择 CSV 或 JSONL 文件');
      return;
    }
    const ok = await ensureToken();
    if (!ok) return;
    setBusy('import');
    try {
      const content = await file.text();
      const body: Record<string, unknown> = {
        filename: file.name,
        content,
        source_client: 'csv-import',
        freshness_level: labels.freshness_level,
        edibility: labels.edibility,
        storage_hours: labels.storage_hours === '' ? undefined : Number(labels.storage_hours),
        sensory_score: labels.sensory_score === '' ? undefined : Number(labels.sensory_score),
        note: labels.note || undefined,
      };
      if (newBatch) {
        body.batch = {
          food_category: batchForm.food_category,
          food_sub_code: batchForm.food_sub_code || undefined,
          food_sub_name: batchForm.food_sub_name || undefined,
          env_domain: batchForm.env_domain,
        };
      } else if (targetBatch) {
        body.batch_id = Number(targetBatch);
      } else {
        toast.error('请选择目标批次，或勾选「新建批次」');
        setBusy(null);
        return;
      }
      const res = await apiSend<UploadResult>('POST', '/samples/import', body);
      setImportResult(res);
      toast.success('导入成功', `${res.sample_code} · ${res.frame_count} 帧`);
      await load();
    } catch (err) {
      toast.error('导入失败', (err as Error).message);
    } finally {
      setBusy(null);
    }
  }, [file, ensureToken, labels, newBatch, batchForm, targetBatch, load, toast]);

  const curlExample = useMemo(
    () => `curl -X POST https://zouyuhang.online/olfaction/api/samples/upload \\
  -H "Content-Type: application/json" \\
  -H "X-Dataset-Token: $DATASET_TOKEN" \\
  -d '{"source_client":"qt-host","device_id":"Olfaction-ESP32",
       "batch_id":1,"freshness_level":"fresh","edibility":"edible",
       "storage_hours":12.5,"sensory_score":5,
       "frames":[{"rel_ms":0,"phase":"baseline","temp_c":4.2,
         "humidity_pct":78.1,"pressure_hpa":1013.2,"gas_kohm":48.5,
         "co2_ppm":620,"heat_stable":true}]}'`,
    [],
  );

  const pandasCode = `import pandas as pd
df = pd.read_csv("olfaction_features.csv", encoding="utf-8-sig")
X = df.drop(columns=["sample_code", "batch_code",
                     "freshness_level", "qc_status"])`;

  const torchCode = `import json, torch
rows = [json.loads(l) for l in open("olfaction_timeseries.jsonl")]
X = torch.tensor([[(f["gas_kohm"] or 0.0) for f in r["frames"]]
                  for r in rows])  # B × T`;

  return (
    <div className="mx-auto max-w-[1160px] px-5 pb-14 pt-8 sm:px-6">
      <SectionHead
        eyebrow="Versioning & Export"
        title="版本冻结与算法导出"
        desc="先按物理批次分层切分 train / val / test，再冻结可复现版本并记录 SHA-256 清单；训练包支持扁平特征表与完整时序两条通道。"
        right={
          <>
            <Badge className={hasToken ? 'border-emerald/30 text-emerald' : 'border-amber/30 text-amber'} dot>
              {hasToken ? '写操作已授权' : '写操作需要令牌'}
            </Badge>
            <button type="button" className="btn h-8 px-2.5 text-[11.5px]" onClick={() => void load()}>
              <RefreshCw size={12} className={loading ? 'animate-spin' : ''} /> 刷新
            </button>
          </>
        }
      />

      {error ? (
        <div className="mt-4">
          <ErrorNote message={error} onRetry={() => void load()} />
        </div>
      ) : null}

      <div className="mt-5 grid items-start gap-3 lg:grid-cols-2">
        {/* 切分 */}
        <Panel className="min-w-0">
          <div className="flex items-start justify-between gap-3">
            <div>
              <div className="flex items-center gap-1.5 text-[13px] font-semibold">
                <Split size={13} className="text-cyan" /> 按批次分层切分
              </div>
              <p className="mt-1 text-[11px] leading-4 text-muted">
                70 / 15 / 15，每个大类内部独立随机；同一物理批次只会落入一个 split。
              </p>
            </div>
            <span className="chip h-5 text-[9.5px] text-faint">anti-leak</span>
          </div>

          <div className="mt-3 flex flex-wrap items-end gap-2">
            <div className="w-[128px]">
              <label className="label-xs mb-1 block" htmlFor="seed">随机种子（可选）</label>
              <input
                id="seed"
                className="field tnum"
                placeholder="留空自动"
                value={seed}
                onChange={(e) => setSeed(e.target.value.replace(/[^0-9]/g, ''))}
              />
            </div>
            <button type="button" className="btn btn-primary h-[34px] px-3 text-[12px]" onClick={() => void doSplit()} disabled={busy !== null}>
              {busy === 'split' ? <Loader2 size={12} className="animate-spin" /> : <Split size={12} />} 执行切分
            </button>
            <div className="ml-auto flex items-center gap-1.5 text-[10px] text-faint">
              {!hasToken ? <Lock size={10} /> : <ShieldCheck size={10} className="text-emerald" />}
              需要令牌
            </div>
          </div>

          {splitResult ? (
            <div className="mt-3 rounded-[10px] border border-line/[0.08] bg-line/[0.02] p-3">
              <div className="flex items-center justify-between text-[10.5px]">
                <span className="text-muted">切分结果</span>
                <span className="tnum text-faint">seed {splitResult.seed}</span>
              </div>
              <div className="mt-2 grid grid-cols-3 gap-2">
                {(['train', 'val', 'test'] as const).map((k) => (
                  <div key={k} className="rounded-[8px] border border-line/[0.07] px-2 py-1.5">
                    <div className="text-[9.5px] text-faint">{SPLIT_LABEL[k]}</div>
                    <div className="tnum text-[14px]">{splitResult.split[k]}</div>
                  </div>
                ))}
              </div>
              <div className="mt-2 space-y-1">
                {Object.entries(splitResult.perCategory).map(([cat, v]) => (
                  <div key={cat} className="flex items-center justify-between text-[10px] text-faint">
                    <span>{CATEGORY_LABEL[cat as FoodCategory] ?? cat}</span>
                    <span className="tnum">
                      {v.total} 批次 → {v.train}/{v.val}/{v.test}
                    </span>
                  </div>
                ))}
              </div>
            </div>
          ) : null}
        </Panel>

        {/* 冻结 */}
        <Panel className="min-w-0">
          <div className="flex items-start justify-between gap-3">
            <div>
              <div className="flex items-center gap-1.5 text-[13px] font-semibold">
                <Package size={13} className="text-emerald" /> 冻结数据集版本
              </div>
              <p className="mt-1 text-[11px] leading-4 text-muted">
                快照记录样本数、切分计数、类别分布与清单指纹，供论文复现与版本对比。
              </p>
            </div>
          </div>

          <div className="mt-3 grid grid-cols-2 gap-2">
            <div>
              <label className="label-xs mb-1 block" htmlFor="vt">版本号（留空自动）</label>
              <input id="vt" className="field tnum" placeholder="v1.0-20261212" value={versionTag} onChange={(e) => setVersionTag(e.target.value)} />
            </div>
            <div>
              <label className="label-xs mb-1 block" htmlFor="vq">纳入范围</label>
              <select id="vq" className="field" value={versionQc} onChange={(e) => setVersionQc(e.target.value)}>
                {FILTER_OPTIONS.map((o) => (
                  <option key={o.v} value={o.v}>{o.label}</option>
                ))}
              </select>
            </div>
          </div>
          <div className="mt-2">
            <label className="label-xs mb-1 block" htmlFor="vd">说明</label>
            <input id="vd" className="field" placeholder="如：肉类 45 批次 + 果蔬各 30 批次，含冰箱/室温双域" value={versionDesc} onChange={(e) => setVersionDesc(e.target.value)} />
          </div>
          <div className="mt-3 flex items-center gap-2">
            <button type="button" className="btn btn-primary h-[34px] px-3 text-[12px]" onClick={() => void doFreeze()} disabled={busy !== null}>
              {busy === 'freeze' ? <Loader2 size={12} className="animate-spin" /> : <Package size={12} />} 冻结当前版本
            </button>
            {hasToken ? (
              <span className="flex items-center gap-1 text-[10px] text-emerald"><ShieldCheck size={10} /> 已授权</span>
            ) : (
              <span className="flex items-center gap-1 text-[10px] text-amber"><Lock size={10} /> 需要令牌</span>
            )}
          </div>

          {lastFrozen ? (
            <div className="mt-3 rounded-[10px] border border-emerald/20 bg-emerald/[0.05] p-3">
              <div className="flex items-center gap-1.5 text-[11px] font-medium text-emerald">
                <Check size={12} /> {lastFrozen.version_tag}
              </div>
              <div className="mt-1.5 grid grid-cols-4 gap-2 text-[10px]">
                <div><div className="text-faint">样本</div><div className="tnum">{lastFrozen.total_samples}</div></div>
                <div><div className="text-faint">批次</div><div className="tnum">{lastFrozen.total_batches}</div></div>
                <div><div className="text-faint">train</div><div className="tnum">{lastFrozen.train_count}</div></div>
                <div><div className="text-faint">val/test</div><div className="tnum">{lastFrozen.val_count}/{lastFrozen.test_count}</div></div>
              </div>
              <div className="tnum mt-1.5 break-all text-[9px] text-faint">sha256 {lastFrozen.sha256_manifest}</div>
            </div>
          ) : null}
        </Panel>

        {/* 导出 */}
        <Panel className="min-w-0">
          <div className="flex items-start justify-between gap-3">
            <div>
              <div className="flex items-center gap-1.5 text-[13px] font-semibold">
                <Download size={13} className="text-amber" /> 导出算法训练包
              </div>
              <p className="mt-1 text-[11px] leading-4 text-muted">
                只读接口，无需令牌；筛选条件与数据集工作台一致。
              </p>
            </div>
            {manifest ? (
              <div className="text-right">
                <div className="tnum text-[13px]">{fmtInt(manifest.totalSamples)}</div>
                <div className="text-[9px] text-faint">匹配样本</div>
              </div>
            ) : null}
          </div>

          <div className="mt-3 grid grid-cols-3 gap-2">
            <select className="field" value={exportQc} onChange={(e) => setExportQc(e.target.value)}>
              {FILTER_OPTIONS.map((o) => (
                <option key={o.v} value={o.v}>{o.label}</option>
              ))}
            </select>
            <select className="field" value={exportSplit} onChange={(e) => setExportSplit(e.target.value)}>
              <option value="">全部 split</option>
              {(['train', 'val', 'test', 'unassigned'] as const).map((s) => (
                <option key={s} value={s}>{SPLIT_LABEL[s]}</option>
              ))}
            </select>
            <select className="field" value={exportCategory} onChange={(e) => setExportCategory(e.target.value)}>
              {CATEGORY_OPTIONS.map((o) => (
                <option key={o.v} value={o.v}>{o.label}</option>
              ))}
            </select>
          </div>

          <div className="mt-3 grid gap-2 sm:grid-cols-2">
            <button
              type="button"
              className="btn h-[38px] justify-start gap-2 px-3 text-[12px]"
              onClick={() => triggerDownload('/export/features.csv', exportFilters)}
            >
              <FileSpreadsheet size={14} className="text-emerald" />
              <span className="flex-1 text-left">features.csv</span>
              <span className="text-[9.5px] text-faint">UTF-8 BOM</span>
            </button>
            <button
              type="button"
              className="btn h-[38px] justify-start gap-2 px-3 text-[12px]"
              onClick={() => triggerDownload('/export/timeseries.jsonl', exportFilters)}
            >
              <FileJson size={14} className="text-cyan" />
              <span className="flex-1 text-left">timeseries.jsonl</span>
              <span className="text-[9.5px] text-faint">逐行样本</span>
            </button>
          </div>

          <div className="mt-2 flex items-center justify-between gap-2">
            <a
              className="text-[10px] text-cyan hover:underline"
              href={downloadUrl('/export/dataset-manifest.json', exportFilters)}
              target="_blank"
              rel="noreferrer"
            >
              查看清单 JSON（论文附录用）
            </a>
            <span className="tnum text-[9.5px] text-faint">
              {manifest ? `${fmtInt(manifest.totalFrames)} 帧` : '--'}
            </span>
          </div>

          <div className="mt-3 space-y-2">
            <Code code={pandasCode} label="pandas · 3 行" />
            <Code code={torchCode} label="PyTorch · 3 行" />
          </div>
        </Panel>

        {/* 采集 / 导入 */}
        <Panel className="min-w-0">
          <div className="flex items-center justify-between gap-2">
            <div className="flex items-center gap-1.5 text-[13px] font-semibold">
              <FlaskConical size={13} className="text-violet" /> 采集与导入
            </div>
            <div className="flex rounded-md border border-line/[0.1] p-0.5">
              <button
                type="button"
                onClick={() => setMode('import')}
                className={`rounded px-2 py-1 text-[10.5px] transition ${mode === 'import' ? 'bg-emerald/15 text-emerald' : 'text-muted'}`}
              >
                文件导入
              </button>
              <button
                type="button"
                onClick={() => setMode('upload')}
                className={`rounded px-2 py-1 text-[10.5px] transition ${mode === 'upload' ? 'bg-emerald/15 text-emerald' : 'text-muted'}`}
              >
                上位机直传
              </button>
            </div>
          </div>

          {mode === 'upload' ? (
            <div className="mt-3">
              <p className="text-[11px] leading-4 text-muted">
                上位机（Qt / Modbus / H5）直接 POST 时序帧，服务端在事务内写样本与帧并计算全部统计特征。
              </p>
              <div className="mt-2.5">
                <Code code={curlExample} label="POST /api/samples/upload" />
              </div>
              <div className="mt-2 flex items-center justify-between gap-2">
                <button type="button" className="btn h-8 px-2.5 text-[11px]" onClick={() => void doPing()}>
                  <Terminal size={11} /> 连通性 / 令牌自检
                </button>
                {pingInfo ? (
                  <div className="flex items-center gap-1.5 text-[10px]">
                    <Badge className={pingInfo.dbReady ? 'border-emerald/30 text-emerald' : 'border-rose/30 text-rose'}>
                      DB {pingInfo.dbReady ? 'ready' : 'down'}
                    </Badge>
                    <Badge className={pingInfo.authOk ? 'border-emerald/30 text-emerald' : 'border-amber/30 text-amber'}>
                      Token {pingInfo.authOk ? 'ok' : pingInfo.authRequired ? 'invalid' : 'disabled'}
                    </Badge>
                    <span className="tnum text-faint">{fmtInt(pingInfo.totalSamples ?? 0)} 样本</span>
                  </div>
                ) : null}
              </div>
              <div className="mt-2.5 rounded-[9px] border border-line/[0.08] bg-line/[0.02] px-2.5 py-2 text-[10px] leading-4 text-faint">
                请求头必须携带 <span className="tnum text-muted">X-Dataset-Token</span>；未携带时返回
                <span className="tnum text-muted"> 401</span>。GET 查询接口始终开放只读。
              </div>
            </div>
          ) : (
            <div className="mt-3">
              <div
                onDragOver={(e) => { e.preventDefault(); setDragging(true); }}
                onDragLeave={() => setDragging(false)}
                onDrop={(e) => {
                  e.preventDefault();
                  setDragging(false);
                  const f = e.dataTransfer.files?.[0];
                  if (f) onFile(f);
                }}
                onClick={() => fileInput.current?.click()}
                className={`flex cursor-pointer flex-col items-center justify-center gap-1.5 rounded-[10px] border border-dashed px-4 py-6 transition ${
                  dragging ? 'border-emerald/50 bg-emerald/[0.06]' : 'border-line/15 hover:border-emerald/30'
                }`}
              >
                <UploadCloud size={18} className={dragging ? 'text-emerald' : 'text-faint'} />
                <div className="text-[11.5px]">
                  {file ? <span className="tnum text-ink">{file.name}</span> : '拖入 CSV / JSONL，或点击选择文件'}
                </div>
                <div className="text-[9.5px] text-faint">
                  CSV 表头支持 rel_ms / temp_c / humidity_pct / pressure_hpa / gas_kohm / co2_ppm / heat_stable / phase
                </div>
                <input
                  ref={fileInput}
                  type="file"
                  accept=".csv,.jsonl,.ndjson,.txt,.json"
                  className="hidden"
                  onChange={(e) => onFile(e.target.files?.[0] ?? null)}
                />
              </div>

              <div className="mt-2.5 grid grid-cols-2 gap-2">
                <div>
                  <label className="label-xs mb-1 block">目标批次</label>
                  <select
                    className="field"
                    value={newBatch ? '__new__' : targetBatch}
                    onChange={(e) => {
                      if (e.target.value === '__new__') { setNewBatch(true); setTargetBatch(''); }
                      else { setNewBatch(false); setTargetBatch(e.target.value); }
                    }}
                  >
                    <option value="">选择已有批次…</option>
                    <option value="__new__">＋ 新建批次</option>
                    {batches.map((b) => (
                      <option key={b.id} value={b.id}>
                        {b.batch_code}（{b.sample_count}）
                      </option>
                    ))}
                  </select>
                </div>
                <div>
                  <label className="label-xs mb-1 block">新鲜度</label>
                  <select className="field" value={labels.freshness_level} onChange={(e) => setLabels((l) => ({ ...l, freshness_level: e.target.value }))}>
                    {(['fresh', 'sub_fresh', 'spoiled', 'na'] as const).map((f) => (
                      <option key={f} value={f}>{FRESHNESS_LABEL[f]}</option>
                    ))}
                  </select>
                </div>
              </div>

              {newBatch ? (
                <div className="mt-2 grid grid-cols-2 gap-2">
                  <select className="field" value={batchForm.food_category} onChange={(e) => setBatchForm((b) => ({ ...b, food_category: e.target.value }))}>
                    {(['meat', 'fruit', 'vegetable', 'blank', 'mixed'] as FoodCategory[]).map((c) => (
                      <option key={c} value={c}>{CATEGORY_LABEL[c]}</option>
                    ))}
                  </select>
                  <select className="field" value={batchForm.env_domain} onChange={(e) => setBatchForm((b) => ({ ...b, env_domain: e.target.value }))}>
                    <option value="fridge_4c">冰箱 4℃</option>
                    <option value="room_25c">室温 25℃</option>
                    <option value="chamber">恒温腔</option>
                    <option value="mixed_odor">混合气味</option>
                  </select>
                  <input className="field" placeholder="子类编码，如 beef" value={batchForm.food_sub_code} onChange={(e) => setBatchForm((b) => ({ ...b, food_sub_code: e.target.value }))} />
                  <input className="field" placeholder="子类名称，如 牛肉" value={batchForm.food_sub_name} onChange={(e) => setBatchForm((b) => ({ ...b, food_sub_name: e.target.value }))} />
                </div>
              ) : null}

              <div className="mt-2 grid grid-cols-3 gap-2">
                <input className="field" placeholder="存放时长 h" value={labels.storage_hours} onChange={(e) => setLabels((l) => ({ ...l, storage_hours: e.target.value }))} />
                <input className="field" placeholder="感官 1-5" value={labels.sensory_score} onChange={(e) => setLabels((l) => ({ ...l, sensory_score: e.target.value }))} />
                <input className="field" placeholder="备注" value={labels.note} onChange={(e) => setLabels((l) => ({ ...l, note: e.target.value }))} />
              </div>

              <div className="mt-2.5 flex items-center gap-2">
                <button type="button" className="btn btn-primary h-[34px] px-3 text-[12px]" onClick={() => void doImport()} disabled={busy !== null || !file}>
                  {busy === 'import' ? <Loader2 size={12} className="animate-spin" /> : <UploadCloud size={12} />} 解析并入库
                </button>
                {file ? (
                  <button type="button" className="btn btn-ghost h-[34px] px-2 text-[11px]" onClick={() => onFile(null)}>
                    <X size={11} /> 清除
                  </button>
                ) : null}
                <span className="ml-auto text-[9.5px] text-faint">入库时自动计算特征</span>
              </div>

              {importResult ? (
                <div className="mt-2.5 rounded-[10px] border border-emerald/20 bg-emerald/[0.05] p-3">
                  <div className="flex items-center justify-between">
                    <span className="text-[11px] font-medium text-emerald">入库成功</span>
                    <span className="tnum text-[9.5px] text-faint">{importResult.batch_code}</span>
                  </div>
                  <div className="tnum mt-1 break-all text-[11px]">{importResult.sample_code}</div>
                  <div className="mt-2 grid grid-cols-3 gap-2 text-[10px]">
                    <div><div className="text-faint">帧数</div><div className="tnum">{importResult.frame_count}</div></div>
                    <div><div className="text-faint">R0</div><div className="tnum">{fmtNum(importResult.features.r0_gas_kohm, 2)}</div></div>
                    <div><div className="text-faint">Rs/R0 min</div><div className="tnum">{fmtNum(importResult.features.gas_ratio_min, 3)}</div></div>
                    <div><div className="text-faint">Rs 斜率</div><div className="tnum">{fmtNum(importResult.features.gas_slope, 4)}</div></div>
                    <div><div className="text-faint">绝对湿度</div><div className="tnum">{fmtNum(importResult.features.abs_humidity_gm3, 2)}</div></div>
                    <div><div className="text-faint">稳定帧</div><div className="tnum">{fmtNum((importResult.features.heat_stable_ratio ?? 0) * 100, 1)}%</div></div>
                  </div>
                </div>
              ) : null}
            </div>
          )}
        </Panel>
      </div>

      {/* 版本表 */}
      <Panel className="mt-3" padded={false}>
        <div className="flex items-center justify-between border-b border-line/[0.07] px-4 py-2.5">
          <div className="flex items-center gap-1.5 text-[12px] font-medium">
            <Package size={12} className="text-emerald" /> 已冻结版本
          </div>
          <span className="tnum text-[10px] text-faint">{versions.length}</span>
        </div>
        {versions.length === 0 ? (
          <Empty title="尚无冻结版本" desc="完成切分后点击「冻结当前版本」，即可得到带 SHA-256 清单指纹的可复现快照。" />
        ) : (
          <div className="overflow-x-auto">
            <table className="w-full min-w-[720px] border-collapse">
              <thead>
                <tr className="border-b border-line/[0.07]">
                  <th className="table-head px-4 py-2 text-left">版本号</th>
                  <th className="table-head px-2 py-2 text-right">批次</th>
                  <th className="table-head px-2 py-2 text-right">样本</th>
                  <th className="table-head px-2 py-2 text-right">train</th>
                  <th className="table-head px-2 py-2 text-right">val</th>
                  <th className="table-head px-2 py-2 text-right">test</th>
                  <th className="table-head px-2 py-2 text-left">sha256</th>
                  <th className="table-head px-4 py-2 text-right">冻结时间</th>
                </tr>
              </thead>
              <tbody>
                {versions.map((v) => (
                  <tr key={v.id} className="border-b border-line/[0.045]">
                    <td className="px-4 py-2">
                      <div className="text-[11.5px] font-medium">{v.version_tag}</div>
                      {v.description ? <div className="max-w-[260px] truncate text-[9.5px] text-faint">{v.description}</div> : null}
                    </td>
                    <td className="tnum px-2 py-2 text-right text-[11.5px]">{v.total_batches}</td>
                    <td className="tnum px-2 py-2 text-right text-[11.5px]">{v.total_samples}</td>
                    <td className="tnum px-2 py-2 text-right text-[11.5px] text-cyan">{v.train_count}</td>
                    <td className="tnum px-2 py-2 text-right text-[11.5px] text-violet">{v.val_count}</td>
                    <td className="tnum px-2 py-2 text-right text-[11.5px] text-amber">{v.test_count}</td>
                    <td className="px-2 py-2">
                      <span className="tnum text-[9.5px] text-faint">{v.sha256_manifest ? `${v.sha256_manifest.slice(0, 12)}…` : '--'}</span>
                    </td>
                    <td className="tnum px-4 py-2 text-right text-[10.5px] text-muted">{fmtTime(v.created_at)}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
      </Panel>

      <Panel className="mt-3">
        <div className="label-xs mb-2">上位机接入速查</div>
        <KeyValue
          columns={2}
          items={[
            { k: 'GET /api/ping', v: <span className="tnum">连通性 + 令牌自检</span> },
            { k: 'POST /api/samples/upload', v: <span className="tnum">时序帧直传（需令牌）</span> },
            { k: 'POST /api/samples/import', v: <span className="tnum">CSV / JSONL 离线导入</span> },
            { k: 'GET /api/export/features.csv', v: <span className="tnum">扁平特征表</span> },
            { k: 'POST /api/batches', v: <span className="tnum">创建物理批次</span> },
            { k: 'PATCH /api/samples/:id', v: <span className="tnum">审核 / 改标签</span> },
          ]}
        />
        <div className="mt-3 text-[10px] leading-4 text-faint">
          当前页面令牌状态：{getToken() ? '已保存在本机 localStorage' : '未设置'}。
          {token ? ' 令牌不会写入任何导出文件或日志。' : ''}
        </div>
      </Panel>
    </div>
  );
}
