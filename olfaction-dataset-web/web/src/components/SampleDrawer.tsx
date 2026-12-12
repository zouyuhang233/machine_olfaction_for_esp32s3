import { useCallback, useEffect, useMemo, useState } from 'react';
import { Link } from 'react-router-dom';
import type { EChartsOption } from 'echarts';
import {
  Check, ChevronRight, Clock3, Database, Loader2, ShieldCheck, Trash2, TriangleAlert, X,
} from 'lucide-react';
import { EChart } from './EChart';
import { Badge, ErrorNote, KeyValue, Loading } from './ui';
import { usePalette, baseAxisStyle, baseTooltipStyle } from '../lib/palette';
import { useToken } from '../app/TokenContext';
import { useToast } from '../app/ToastContext';
import { apiGet, apiSend } from '../lib/api';
import {
  CATEGORY_LABEL, ENV_LABEL, FRESHNESS_LABEL, FRESHNESS_TONE, PHASE_LABEL, QC_LABEL, QC_TONE,
  SPLIT_LABEL, SPLIT_TONE, fmtDuration, fmtNum, fmtTime,
} from '../lib/format';
import type { Frame, SampleDetail } from '../lib/types';

const PHASE_BG: Record<string, string> = {
  baseline: 'rgba(6,182,212,0.055)',
  exposure: 'rgba(16,185,129,0.055)',
  recovery: 'rgba(245,176,65,0.05)',
};

const PHASE_SWATCH: Record<string, string> = {
  baseline: 'rgba(6,182,212,0.30)',
  exposure: 'rgba(16,185,129,0.30)',
  recovery: 'rgba(245,176,65,0.28)',
};

type PhaseArea = { name: string; itemStyle: { color: string }; pair: [number, number] };

/** 把连续同相位的帧合并成 markArea 区间 */
function buildPhaseAreas(frames: Frame[], scale: number): PhaseArea[] {
  if (!frames.length) return [];
  const out: PhaseArea[] = [];
  let cur = frames[0].phase;
  let start = frames[0].rel_ms / scale;
  const push = (phase: string, from: number, to: number) => {
    out.push({
      name: PHASE_LABEL[phase] ?? phase,
      itemStyle: { color: PHASE_BG[phase] ?? 'transparent' },
      pair: [Math.round(from * 10) / 10, Math.round(to * 10) / 10],
    });
  };
  for (let i = 1; i < frames.length; i += 1) {
    if (frames[i].phase !== cur) {
      const end = frames[i].rel_ms / scale;
      push(cur, start, end);
      cur = frames[i].phase;
      start = end;
    }
  }
  push(cur, start, frames[frames.length - 1].rel_ms / scale);
  return out;
}

/** 多通道同步波形：Rs / CO₂ / 温湿度，三段相位底色 */
function useWaveOption(detail: SampleDetail | null): EChartsOption | null {
  const p = usePalette();
  return useMemo(() => {
    if (!detail || !detail.frames.length) return null;
    const frames = detail.frames;
    const stride = Math.max(1, Math.ceil(frames.length / 1400));
    const data = stride === 1 ? frames : frames.filter((_, i) => i % stride === 0 || i === frames.length - 1);
    const maxRel = Math.max(...frames.map((f) => f.rel_ms));
    const scale = maxRel > 180000 ? 60000 : 1000;
    const xUnit = scale === 60000 ? 'min' : 's';
    const xs = (ms: number) => Math.round((ms / scale) * 10) / 10;
    const phases = buildPhaseAreas(frames, scale);
    const axis = baseAxisStyle(p);
    const tooltip = baseTooltipStyle(p);
    const markArea = {
      silent: true,
      data: phases.map((ph) => [
        { xAxis: ph.pair[0], itemStyle: ph.itemStyle },
        { xAxis: ph.pair[1] },
      ]),
    };

    const grid = [
      { left: 52, right: 16, top: 16, height: '23%' },
      { left: 52, right: 16, top: '38%', height: '20%' },
      { left: 52, right: 46, top: '66%', height: '24%' },
    ];

    const makeX = (idx: number, show: boolean) => ({
      type: 'value' as const,
      gridIndex: idx,
      min: 0,
      max: xs(maxRel),
      axisLine: { lineStyle: { color: p.line } },
      axisTick: { show: false },
      splitLine: { show: false },
      axisLabel: show ? { ...axis.axisLabel, formatter: (v: number) => `${v}${xUnit}` } : { show: false },
    });

    const yAxisBase = (idx: number, color: string) => ({
      type: 'value' as const,
      gridIndex: idx,
      scale: true,
      axisLine: { show: false },
      axisTick: { show: false },
      splitLine: { lineStyle: { color: p.grid, type: 'dashed' as const } },
      axisLabel: { color, fontSize: 9.5, fontFamily: 'JetBrains Mono, monospace' },
    });

    const option = {
      animation: false,
      backgroundColor: 'transparent',
      grid,
      tooltip: {
        trigger: 'axis',
        axisPointer: { type: 'line', lineStyle: { color: p.emerald, width: 1, type: 'solid', opacity: 0.5 } },
        ...tooltip,
      },
      axisPointer: { link: [{ xAxisIndex: 'all' }] },
      dataZoom: [{ type: 'inside', xAxisIndex: [0, 1, 2], filterMode: 'none' }],
      xAxis: [makeX(0, false), makeX(1, false), makeX(2, true)],
      yAxis: [
        yAxisBase(0, p.emerald),
        yAxisBase(1, p.cyan),
        yAxisBase(2, p.amber),
        { ...yAxisBase(2, p.violet), position: 'right' as const, splitLine: { show: false } },
      ],
      series: [
        {
          name: 'Rs',
          type: 'line',
          xAxisIndex: 0,
          yAxisIndex: 0,
          showSymbol: false,
          connectNulls: false,
          lineStyle: { width: 1.3, color: p.emerald },
          areaStyle: {
            color: {
              type: 'linear',
              x: 0, y: 0, x2: 0, y2: 1,
              colorStops: [
                { offset: 0, color: 'rgba(16,185,129,0.22)' },
                { offset: 1, color: 'rgba(16,185,129,0)' },
              ],
            },
          },
          data: data.map((f) => [xs(f.rel_ms), f.gas_kohm]),
          markArea,
        },
        {
          name: 'CO₂',
          type: 'line',
          xAxisIndex: 1,
          yAxisIndex: 1,
          showSymbol: false,
          connectNulls: false,
          lineStyle: { width: 1.3, color: p.cyan },
          data: data.map((f) => [xs(f.rel_ms), f.co2_ppm]),
        },
        {
          name: '温度',
          type: 'line',
          xAxisIndex: 2,
          yAxisIndex: 2,
          showSymbol: false,
          connectNulls: false,
          lineStyle: { width: 1.2, color: p.amber },
          data: data.map((f) => [xs(f.rel_ms), f.temp_c]),
        },
        {
          name: '湿度',
          type: 'line',
          xAxisIndex: 2,
          yAxisIndex: 3,
          showSymbol: false,
          connectNulls: false,
          lineStyle: { width: 1.2, color: p.violet, type: 'dashed' },
          data: data.map((f) => [xs(f.rel_ms), f.humidity_pct]),
        },
      ],
    };
    return option as EChartsOption;
  }, [detail, p]);
}

function FeatureRow({ k, v, unit }: { k: string; v: number | null; unit?: string }) {
  return (
    <div className="flex items-baseline justify-between gap-2 border-b border-line/[0.05] py-1.5">
      <span className="text-[10.5px] text-muted">{k}</span>
      <span className="tnum text-[11.5px] text-ink">
        {fmtNum(v, 3)}
        {v !== null && unit ? <span className="ml-0.5 text-[9.5px] text-faint">{unit}</span> : null}
      </span>
    </div>
  );
}

export function SampleDrawer({ sampleId, onClose, onChanged }: {
  sampleId: number | null;
  onClose: () => void;
  onChanged?: () => void;
}) {
  const [detail, setDetail] = useState<SampleDetail | null>(null);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [busy, setBusy] = useState<'verified' | 'rejected' | 'delete' | null>(null);
  const { ensureToken, hasToken } = useToken();
  const toast = useToast();
  const option = useWaveOption(detail);

  const load = useCallback(async (id: number) => {
    setLoading(true);
    setError(null);
    try {
      const res = await apiGet<SampleDetail>(`/samples/${id}`);
      setDetail(res);
    } catch (err) {
      setError((err as Error).message);
      setDetail(null);
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    if (sampleId === null) {
      setDetail(null);
      return;
    }
    void load(sampleId);
  }, [sampleId, load]);

  useEffect(() => {
    if (sampleId === null) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') onClose();
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [sampleId, onClose]);

  const patchQc = useCallback(
    async (status: 'verified' | 'rejected') => {
      if (!detail) return;
      const ok = await ensureToken();
      if (!ok) return;
      setBusy(status);
      try {
        await apiSend('PATCH', `/samples/${detail.item.id}`, { qc_status: status });
        toast.success(status === 'verified' ? '已通过质检' : '已标记剔除', detail.item.sample_code);
        await load(detail.item.id);
        onChanged?.();
      } catch (err) {
        toast.error('审核失败', (err as Error).message);
      } finally {
        setBusy(null);
      }
    },
    [detail, ensureToken, load, onChanged, toast],
  );

  const remove = useCallback(async () => {
    if (!detail) return;
    const ok = await ensureToken();
    if (!ok) return;
    if (!window.confirm(`确认删除样本 ${detail.item.sample_code} 及其全部时序帧？此操作不可恢复。`)) return;
    setBusy('delete');
    try {
      await apiSend('DELETE', `/samples/${detail.item.id}`);
      toast.success('样本已删除', detail.item.sample_code);
      onChanged?.();
      onClose();
    } catch (err) {
      toast.error('删除失败', (err as Error).message);
    } finally {
      setBusy(null);
    }
  }, [detail, ensureToken, onChanged, onClose, toast]);

  if (sampleId === null) return null;

  const s = detail?.item;
  const frames = detail?.frames ?? [];
  const phaseCounts = frames.reduce<Record<string, number>>((acc, f) => {
    acc[f.phase] = (acc[f.phase] ?? 0) + 1;
    return acc;
  }, {});

  return (
    <div className="fixed inset-0 z-[70] flex justify-end">
      <div className="absolute inset-0 bg-black/55 backdrop-blur-[2px]" onClick={onClose} />
      <aside className="relative flex h-full w-full max-w-[760px] animate-slide-in flex-col border-l border-line/[0.1] bg-panel shadow-lift">
        {/* 头部 */}
        <div className="flex items-start justify-between gap-4 border-b border-line/[0.08] px-5 py-4">
          <div className="min-w-0">
            <div className="flex items-center gap-2 text-[10px] text-faint">
              <Database size={11} />
              <span className="tnum">ds_samples #{sampleId}</span>
              {s ? <span className="tnum text-faint/70">· {s.source_client}</span> : null}
            </div>
            <div className="mt-1 truncate text-[15px] font-semibold tracking-[-0.01em]">
              {s ? s.sample_code : '读取中…'}
            </div>
            {s ? (
              <div className="mt-1.5 flex flex-wrap items-center gap-1.5">
                <Badge className={FRESHNESS_TONE[s.freshness_level]}>{FRESHNESS_LABEL[s.freshness_level]}</Badge>
                <Badge className={QC_TONE[s.qc_status]}>{QC_LABEL[s.qc_status]}</Badge>
                <Badge className={SPLIT_TONE[s.dataset_split]}>{SPLIT_LABEL[s.dataset_split]}</Badge>
                <Badge>{CATEGORY_LABEL[s.food_category]}</Badge>
                {s.env_domain ? <Badge>{ENV_LABEL[s.env_domain]}</Badge> : null}
              </div>
            ) : null}
          </div>
          <button type="button" onClick={onClose} className="btn h-8 w-8 shrink-0 px-0" aria-label="关闭">
            <X size={15} />
          </button>
        </div>

        {/* 内容 */}
        <div className="flex-1 overflow-y-auto">
          {loading ? <Loading label="加载样本与帧序列…" height={280} /> : null}
          {error ? (
            <div className="p-5">
              <ErrorNote message={error} onRetry={() => void load(sampleId)} />
            </div>
          ) : null}

          {s && !loading ? (
            <div className="space-y-4 p-5">
              {/* 波形 */}
              <div className="card overflow-hidden" style={{ padding: 0 }}>
                <div className="flex flex-wrap items-center justify-between gap-2 border-b border-line/[0.07] px-4 py-2.5">
                  <div className="flex items-center gap-2 text-[11.5px] font-medium">
                    <span className="h-1.5 w-1.5 rounded-full bg-emerald" />
                    多通道同步波形
                    <span className="tnum text-[10px] text-faint">{frames.length} 帧</span>
                  </div>
                  <div className="flex items-center gap-2">
                    {(['baseline', 'exposure', 'recovery'] as const).map((ph) => (
                      <span key={ph} className="flex items-center gap-1 text-[9.5px] text-faint">
                        <span className="h-2 w-3 rounded-[2px]" style={{ background: PHASE_SWATCH[ph] }} />
                        {PHASE_LABEL[ph]}
                        <span className="tnum text-faint/70">{phaseCounts[ph] ?? 0}</span>
                      </span>
                    ))}
                  </div>
                </div>
                <div className="flex flex-wrap items-center gap-x-4 gap-y-1 border-b border-line/[0.05] bg-line/[0.015] px-4 py-1.5">
                  {[
                    { c: 'text-emerald', t: 'Rs kΩ' },
                    { c: 'text-cyan', t: 'CO₂ ppm' },
                    { c: 'text-amber', t: '温度 °C' },
                    { c: 'text-violet', t: '湿度 %RH' },
                  ].map((ch) => (
                    <span key={ch.t} className="flex items-center gap-1.5">
                      <span className={`h-[2px] w-3.5 rounded-full bg-current ${ch.c}`} />
                      <span className="tnum text-[9.5px] text-faint">{ch.t}</span>
                    </span>
                  ))}
                  <span className="ml-auto text-[9px] text-faint/70">滚轮缩放 · 三段底色对应相位</span>
                </div>
                {option ? (
                  <div className="px-1 pb-2 pt-1">
                    <EChart option={option} height={360} />
                  </div>
                ) : (
                  <div className="px-4 py-10 text-center text-[11.5px] text-faint">该样本没有时序帧记录</div>
                )}
              </div>

              {/* 采集信息 */}
              <div className="grid gap-3 sm:grid-cols-2">
                <div className="card-flat p-3.5">
                  <div className="label-xs mb-2 flex items-center gap-1.5">
                    <Clock3 size={10} /> 采集窗口
                  </div>
                  <KeyValue
                    columns={1}
                    items={[
                      { k: '开始', v: <span className="tnum">{fmtTime(s.started_at)}</span> },
                      { k: '结束', v: <span className="tnum">{fmtTime(s.ended_at)}</span> },
                      { k: '时长', v: <span className="tnum">{fmtDuration(s.started_at, s.ended_at)}</span> },
                      {
                        k: '存放时长',
                        v: <span className="tnum">{s.storage_hours === null ? '--' : `${fmtNum(s.storage_hours, 1)} h`}</span>,
                      },
                      { k: '感官评分', v: <span className="tnum">{s.sensory_score ?? '--'} / 5</span> },
                    ]}
                  />
                </div>
                <div className="card-flat p-3.5">
                  <div className="label-xs mb-2 flex items-center gap-1.5">
                    <ShieldCheck size={10} /> 采集条件
                  </div>
                  <KeyValue
                    columns={1}
                    items={[
                      {
                        k: '批次',
                        v: (
                          <Link className="text-cyan hover:underline" to={`/dataset?batch=${s.batch_id}`}>
                            {s.batch_code}
                          </Link>
                        ),
                      },
                      { k: '设备', v: <span className="tnum">{s.device_id ?? '--'}</span> },
                      { k: '固件', v: <span className="tnum">{s.fw_version ?? '--'}</span> },
                      { k: '加热策略', v: <span className="tnum">{s.heater_profile}</span> },
                      { k: '风扇 PWM', v: <span className="tnum">{s.fan_pwm ?? '--'}</span> },
                    ]}
                  />
                </div>
              </div>

              {/* 特征 */}
              <div className="card-flat p-3.5">
                <div className="mb-1.5 flex items-center justify-between">
                  <div className="label-xs">预计算特征（服务端入库时计算）</div>
                  <span className="tnum text-[9.5px] text-faint">ds_samples</span>
                </div>
                <div className="grid gap-x-6 sm:grid-cols-2">
                  <div>
                    <FeatureRow k="R0 基线均值" v={s.r0_gas_kohm} unit="kΩ" />
                    <FeatureRow k="Rs 均值" v={s.gas_kohm_mean} unit="kΩ" />
                    <FeatureRow k="Rs 最小 / 最大" v={s.gas_kohm_min} unit="kΩ" />
                    <FeatureRow k="Rs 标准差" v={s.gas_kohm_std} unit="kΩ" />
                    <FeatureRow k="最小 Rs/R0" v={s.gas_ratio_min} />
                    <FeatureRow k="Rs 斜率" v={s.gas_slope} unit="kΩ/s" />
                  </div>
                  <div>
                    <FeatureRow k="CO₂ 均值" v={s.co2_ppm_mean} unit="ppm" />
                    <FeatureRow k="CO₂ 峰值" v={s.co2_ppm_max} unit="ppm" />
                    <FeatureRow k="CO₂ 斜率" v={s.co2_slope} unit="ppm/s" />
                    <FeatureRow k="温度均值" v={s.temp_c_mean} unit="°C" />
                    <FeatureRow k="湿度均值" v={s.humidity_pct_mean} unit="%RH" />
                    <FeatureRow k="绝对湿度" v={s.abs_humidity_gm3} unit="g/m³" />
                  </div>
                </div>
                <div className="mt-2 flex flex-wrap items-center gap-x-4 gap-y-1 border-t border-line/[0.06] pt-2 text-[9.5px] text-faint">
                  <span className="tnum">气压 {fmtNum(s.pressure_hpa_mean, 2)} hPa</span>
                  <span className="tnum">加热稳定帧占比 {fmtNum((s.heat_stable_ratio ?? 0) * 100, 1)}%</span>
                  <span className="tnum">帧数 {s.frame_count}</span>
                </div>
              </div>

              {s.note ? (
                <div className="card-flat p-3.5">
                  <div className="label-xs mb-1.5">备注</div>
                  <p className="whitespace-pre-wrap text-[11.5px] leading-5 text-muted">{s.note}</p>
                </div>
              ) : null}
            </div>
          ) : null}
        </div>

        {/* 底部操作 */}
        <div className="flex items-center justify-between gap-2 border-t border-line/[0.08] px-5 py-3">
          <div className="flex items-center gap-1.5 text-[10px] text-faint">
            {hasToken ? (
              <>
                <ShieldCheck size={11} className="text-emerald" /> 已授权，可直接审核
              </>
            ) : (
              <>
                <TriangleAlert size={11} className="text-amber" /> 审核需要访问令牌
              </>
            )}
          </div>
          <div className="flex items-center gap-2">
            <button
              type="button"
              className="btn h-8 px-2.5 text-[11.5px] text-rose hover:border-rose/30"
              onClick={() => void remove()}
              disabled={busy !== null}
            >
              {busy === 'delete' ? <Loader2 size={12} className="animate-spin" /> : <Trash2 size={12} />}
              删除
            </button>
            <button
              type="button"
              className="btn h-8 px-2.5 text-[11.5px]"
              onClick={() => void patchQc('rejected')}
              disabled={busy !== null || !s}
            >
              {busy === 'rejected' ? <Loader2 size={12} className="animate-spin" /> : <X size={12} />}
              剔除
            </button>
            <button
              type="button"
              className="btn btn-primary h-8 px-3 text-[11.5px]"
              onClick={() => void patchQc('verified')}
              disabled={busy !== null || !s}
            >
              {busy === 'verified' ? <Loader2 size={12} className="animate-spin" /> : <Check size={12} />}
              通过审核
              <ChevronRight size={12} />
            </button>
          </div>
        </div>
      </aside>
    </div>
  );
}
