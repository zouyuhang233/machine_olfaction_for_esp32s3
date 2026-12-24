import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { createPortal } from 'react-dom';
import { Link } from 'react-router-dom';
import type { EChartsOption } from 'echarts';
import {
  Activity, CalendarDays, Camera, Check, ChevronLeft, ChevronRight, Clock3, Cpu, Database, FileText, Flame,
  ImagePlus, Loader2, PencilLine, Save, ShieldCheck, SlidersHorizontal, Sparkles, Thermometer, Trash2,
  TriangleAlert, Upload, Wind, X,
} from 'lucide-react';
import { EChart } from './EChart';
import { IconCsvFile, IconDownloadLine } from './IconfontIcons';
import { Badge, ErrorNote, KeyValue, Loading } from './ui';
import { usePalette, baseAxisStyle, baseTooltipStyle } from '../lib/palette';
import { useToken } from '../app/TokenContext';
import { useToast } from '../app/ToastContext';
import { apiGet, apiSend } from '../lib/api';
import { clearAnalyticsCache } from '../lib/analyticsPrefetch';
import {
  CATEGORY_LABEL, EDIBILITY_LABEL, FRESHNESS_LABEL, FRESHNESS_TONE, PHASE_LABEL, QC_DOT, QC_LABEL, QC_TONE,
  SPLIT_LABEL, SPLIT_TONE, extractRecordMeta, extractSampleCsvFiles, extractSamplePhotos, extractTmSummary,
  fmtBytes, fmtDateCn, fmtDateTimeShort, fmtDuration, fmtNum, fmtStorageHours, fmtTime, formatBatchEnv,
  formatHeaterProfile,
} from '../lib/format';
import type { Batch, BatchList, Freshness, SampleCsvFile, SampleDetail, SamplePhoto, TmStep } from '../lib/types';

const TM_STEP_COLORS = ['#3B82F6', '#06B6D4', '#10B981', '#F59E0B', '#F97316', '#EF4444'];

const PHASE_BG_DARK: Record<string, string> = {
  baseline: 'rgba(6, 182, 212, 0.08)',
  exposure: 'rgba(16, 185, 129, 0.085)',
  recovery: 'rgba(245, 176, 65, 0.07)',
};

const PHASE_BG_LIGHT: Record<string, string> = {
  baseline: 'rgba(8, 145, 178, 0.06)',
  exposure: 'rgba(5, 150, 105, 0.065)',
  recovery: 'rgba(217, 119, 6, 0.055)',
};

const PHASE_SWATCH: Record<string, string> = {
  baseline: 'rgba(6, 182, 212, 0.45)',
  exposure: 'rgba(16, 185, 129, 0.45)',
  recovery: 'rgba(245, 176, 65, 0.45)',
};

type PhaseArea = { name: string; itemStyle: { color: string }; pair: [number, number] };

/** 把帧或自定义多阶段元数据转换成 markArea 区间（兼容单阶段 / 三阶段 / 多阶段） */
function buildPhaseAreas(detail: SampleDetail, scale: number, isDark: boolean): PhaseArea[] {
  const frames = detail.frames;
  if (!frames.length) return [];
  const bgMap = isDark ? PHASE_BG_DARK : PHASE_BG_LIGHT;

  const meta = extractRecordMeta(detail.item.extra_features_json);
  if (meta.stages.length > 0) {
    return meta.stages.map((st, idx) => ({
      name: st.name,
      itemStyle: {
        color:
          bgMap[st.phase] ??
          (idx % 2 === 0 ? bgMap.baseline : bgMap.exposure),
      },
      pair: [Math.round((st.start_ms / scale) * 10) / 10, Math.round((st.end_ms / scale) * 10) / 10],
    }));
  }

  const out: PhaseArea[] = [];
  let cur = frames[0].phase;
  let start = frames[0].rel_ms / scale;
  const push = (phase: string, from: number, to: number) => {
    out.push({
      name: PHASE_LABEL[phase] ?? phase,
      itemStyle: { color: bgMap[phase] ?? 'transparent' },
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

/** 多通道同步波形：Rs / CO₂ / 温湿度，优雅网格 + 统一单卡 Tooltip + 阶段底色 */
function useWaveOption(detail: SampleDetail | null): EChartsOption | null {
  const p = usePalette();
  return useMemo(() => {
    if (!detail || !detail.frames.length) return null;
    const frames = detail.frames;
    const stride = Math.max(1, Math.ceil(frames.length / 1400));
    const data = stride === 1 ? frames : frames.filter((_, i) => i % stride === 0 || i === frames.length - 1);
    const maxRel = Math.max(...frames.map((f) => f.rel_ms), 100);
    const scale = maxRel > 180000 ? 60000 : 1000;
    const xUnit = scale === 60000 ? 'min' : 's';
    const xs = (ms: number) => Math.round((ms / scale) * 10) / 10;
    const phases = buildPhaseAreas(detail, scale, p.isDark);
    const axis = baseAxisStyle(p);
    const tooltip = baseTooltipStyle(p);

    const markArea = {
      silent: true,
      label: {
        show: phases.length > 1 && phases.length <= 8,
        position: 'insideTop' as const,
        distance: 5,
        color: p.muted,
        fontSize: 10,
        fontWeight: 500,
      },
      data: phases.map((ph) => [
        { name: ph.name, xAxis: ph.pair[0], itemStyle: ph.itemStyle },
        { xAxis: ph.pair[1] },
      ]),
    };

    const grid = [
      { left: 52, right: 18, top: 20, height: '24%' },
      { left: 52, right: 18, top: '42%', height: '20%' },
      { left: 52, right: 48, top: '69%', height: '22%' },
    ];

    const makeX = (idx: number, show: boolean) => ({
      type: 'value' as const,
      gridIndex: idx,
      min: 0,
      max: xs(maxRel),
      axisLine: { lineStyle: { color: p.line, width: 1 } },
      axisTick: { show: false },
      splitLine: { show: false },
      axisLabel: show
        ? { ...axis.axisLabel, margin: 10, formatter: (v: number) => `${v}${xUnit}` }
        : { show: false },
    });

    const yAxisBase = (idx: number, color: string) => ({
      type: 'value' as const,
      gridIndex: idx,
      scale: true,
      splitNumber: 3,
      axisLine: { show: false },
      axisTick: { show: false },
      splitLine: { lineStyle: { color: p.grid, type: 'dashed' as const, width: 1 } },
      axisLabel: { color, fontSize: 10, margin: 8 },
    });

    const findPhaseName = (xVal: number): string => {
      for (const ph of phases) {
        if (xVal >= ph.pair[0] && xVal <= ph.pair[1]) return ph.name;
      }
      return '';
    };

    const option = {
      animation: false,
      backgroundColor: 'transparent',
      grid,
      tooltip: {
        ...tooltip,
        trigger: 'axis',
        axisPointer: {
          type: 'line',
          lineStyle: { color: p.emerald, width: 1, type: 'dashed' as const, opacity: 0.65 },
        },
        formatter: (params: unknown) => {
          const list = Array.isArray(params) ? params : [];
          if (!list.length) return '';
          const first = list[0] as { data?: [number, number | null]; axisValue?: number };
          const xVal = Number(first.data?.[0] ?? first.axisValue ?? 0);
          const stageName = findPhaseName(xVal);

          // 按通道固定顺序去重，杜绝重复时间戳与乱序
          const byName = new Map<string, number | null>();
          for (const item of list as Array<{ seriesName?: string; data?: [number, number | null] }>) {
            if (item.seriesName && !byName.has(item.seriesName)) {
              byName.set(item.seriesName, item.data?.[1] ?? null);
            }
          }

          const rows: Array<{ name: string; color: string; unit: string; digits: number }> = [
            { name: 'Rs', color: p.emerald, unit: 'kΩ', digits: 2 },
            { name: 'CO₂', color: p.cyan, unit: 'ppm', digits: 0 },
            { name: '温度', color: p.amber, unit: '°C', digits: 2 },
            { name: '湿度', color: p.violet, unit: '%RH', digits: 2 },
          ];

          const header = `<div style="display:flex;align-items:center;justify-content:space-between;gap:14px;margin-bottom:6px;padding-bottom:5px;border-bottom:1px solid ${p.line};font-size:11px;">
            <span style="font-weight:600;color:${p.ink};font-variant-numeric:tabular-nums;">${xVal.toFixed(1)} ${xUnit}</span>
            ${stageName ? `<span style="color:${p.muted};font-size:10.5px;">${stageName}</span>` : ''}
          </div>`;

          const body = rows
            .filter((r) => byName.has(r.name))
            .map((r) => {
              const v = byName.get(r.name);
              const text = v === null || v === undefined ? '--' : `${Number(v).toFixed(r.digits)} ${r.unit}`;
              return `<div style="display:flex;align-items:center;justify-content:space-between;gap:16px;line-height:20px;font-size:11.5px;">
                <span style="display:inline-flex;align-items:center;gap:6px;color:${p.muted};">
                  <span style="width:7px;height:7px;border-radius:999px;background:${r.color};display:inline-block;"></span>
                  ${r.name}
                </span>
                <span style="font-weight:600;color:${p.ink};font-variant-numeric:tabular-nums;">${text}</span>
              </div>`;
            })
            .join('');

          return header + body;
        },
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
          smooth: 0.2,
          showSymbol: false,
          symbol: 'circle',
          symbolSize: 6,
          connectNulls: false,
          itemStyle: { color: p.emerald },
          lineStyle: { width: 1.8, color: p.emerald },
          emphasis: { scale: true, lineStyle: { width: 2.2 } },
          areaStyle: {
            color: {
              type: 'linear',
              x: 0, y: 0, x2: 0, y2: 1,
              colorStops: [
                { offset: 0, color: p.isDark ? 'rgba(16, 185, 129, 0.24)' : 'rgba(5, 150, 105, 0.16)' },
                { offset: 1, color: 'rgba(16, 185, 129, 0)' },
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
          smooth: 0.15,
          showSymbol: false,
          symbol: 'circle',
          symbolSize: 6,
          connectNulls: false,
          itemStyle: { color: p.cyan },
          lineStyle: { width: 1.7, color: p.cyan },
          emphasis: { scale: true, lineStyle: { width: 2.1 } },
          areaStyle: {
            color: {
              type: 'linear',
              x: 0, y: 0, x2: 0, y2: 1,
              colorStops: [
                { offset: 0, color: p.isDark ? 'rgba(6, 182, 212, 0.18)' : 'rgba(8, 145, 178, 0.12)' },
                { offset: 1, color: 'rgba(6, 182, 212, 0)' },
              ],
            },
          },
          data: data.map((f) => [xs(f.rel_ms), f.co2_ppm]),
        },
        {
          name: '温度',
          type: 'line',
          xAxisIndex: 2,
          yAxisIndex: 2,
          smooth: 0.2,
          showSymbol: false,
          symbol: 'circle',
          symbolSize: 5,
          connectNulls: false,
          itemStyle: { color: p.amber },
          lineStyle: { width: 1.5, color: p.amber },
          emphasis: { scale: true, lineStyle: { width: 2 } },
          data: data.map((f) => [xs(f.rel_ms), f.temp_c]),
        },
        {
          name: '湿度',
          type: 'line',
          xAxisIndex: 2,
          yAxisIndex: 3,
          smooth: 0.2,
          showSymbol: false,
          symbol: 'circle',
          symbolSize: 5,
          connectNulls: false,
          itemStyle: { color: p.violet },
          lineStyle: { width: 1.5, color: p.violet, type: 'dashed' as const },
          emphasis: { scale: true, lineStyle: { width: 2 } },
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
      <span className="text-[11px] text-muted">{k}</span>
      <span className="tnum text-[12px] font-medium text-ink">
        {fmtNum(v, 3)}
        {v !== null && unit ? <span className="ml-1 text-[10px] font-normal text-faint">{unit}</span> : null}
      </span>
    </div>
  );
}

/** 读取图片文件并转为 DataURL（大图自动等比压缩到 <= 1800px，上传更快更省流量） */
async function fileToUploadDataUrl(file: File): Promise<{ dataUrl: string; mime: string }> {
  const readAsDataUrl = (f: File) =>
    new Promise<string>((resolve, reject) => {
      const reader = new FileReader();
      reader.onload = () => resolve(String(reader.result || ''));
      reader.onerror = () => reject(new Error('读取图片失败'));
      reader.readAsDataURL(f);
    });

  const rawUrl = await readAsDataUrl(file);
  if (file.size <= 1.2 * 1024 * 1024 || file.type === 'image/gif') {
    return { dataUrl: rawUrl, mime: file.type || 'image/jpeg' };
  }

  return new Promise((resolve) => {
    const img = new Image();
    img.onload = () => {
      const maxDim = 1800;
      let { width, height } = img;
      if (width > maxDim || height > maxDim) {
        const scale = maxDim / Math.max(width, height);
        width = Math.round(width * scale);
        height = Math.round(height * scale);
      }
      const canvas = document.createElement('canvas');
      canvas.width = width;
      canvas.height = height;
      const ctx = canvas.getContext('2d');
      if (!ctx) {
        resolve({ dataUrl: rawUrl, mime: file.type || 'image/jpeg' });
        return;
      }
      ctx.drawImage(img, 0, 0, width, height);
      resolve({ dataUrl: canvas.toDataURL('image/jpeg', 0.86), mime: 'image/jpeg' });
    };
    img.onerror = () => resolve({ dataUrl: rawUrl, mime: file.type || 'image/jpeg' });
    img.src = rawUrl;
  });
}

export function SampleDrawer({
  sampleId, sampleIds, batches: externalBatches, onSelectSample, onClose, onChanged,
}: {
  sampleId: number | null;
  sampleIds?: number[];
  batches?: Batch[];
  onSelectSample?: (id: number) => void;
  onClose: () => void;
  onChanged?: () => void;
}) {
  const [detail, setDetail] = useState<SampleDetail | null>(null);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [busy, setBusy] = useState<'verified' | 'rejected' | 'delete' | null>(null);
  const [editingNote, setEditingNote] = useState(false);
  const [noteDraft, setNoteDraft] = useState('');
  const [savingNote, setSavingNote] = useState(false);
  const [editingLabels, setEditingLabels] = useState(false);
  const [savingLabels, setSavingLabels] = useState(false);
  const [labelBatches, setLabelBatches] = useState<Batch[]>(externalBatches ?? []);
  const [labelDraft, setLabelDraft] = useState({
    batch_id: 0,
    freshness_level: 'na' as Freshness,
    edibility: 'na',
    storage_val: '',
    storage_unit: 'days' as 'days' | 'hours',
    sensory_score: '',
  });
  const [photoUploading, setPhotoUploading] = useState(false);
  const [photoDragOver, setPhotoDragOver] = useState(false);
  const [photoModalOpen, setPhotoModalOpen] = useState(false);
  const [modalDragOver, setModalDragOver] = useState(false);
  const [stagedPhotos, setStagedPhotos] = useState<{ id: string; file: File; previewUrl: string; caption: string }[]>([]);
  const [deletingPhotoId, setDeletingPhotoId] = useState<string | null>(null);
  const [lightboxPhoto, setLightboxPhoto] = useState<SamplePhoto | null>(null);
  const [csvUploading, setCsvUploading] = useState(false);
  const [csvDragOver, setCsvDragOver] = useState(false);
  const [deletingCsvId, setDeletingCsvId] = useState<string | null>(null);
  const [tmChartMode, setTmChartMode] = useState<'norm' | 'raw'>('norm');
  const fileInputRef = useRef<HTMLInputElement | null>(null);
  const csvInputRef = useRef<HTMLInputElement | null>(null);
  const csvDragDepthRef = useRef(0);
  const photoDragDepthRef = useRef(0);
  const modalDragDepthRef = useRef(0);
  const noteCardRef = useRef<HTMLDivElement | null>(null);
  const noteInputRef = useRef<HTMLTextAreaElement | null>(null);
  const labelCardRef = useRef<HTMLDivElement | null>(null);
  const { ensureToken, hasToken } = useToken();
  const toast = useToast();
  const p = usePalette();
  const option = useWaveOption(detail);

  const tmSummary = useMemo(() => extractTmSummary(detail?.item.extra_features_json), [detail?.item.extra_features_json]);
  const tmWaveOption = useMemo<EChartsOption | null>(() => {
    if (!detail || !detail.frames.length) return null;
    const tmFrames = detail.frames.filter((f) => Array.isArray(f.tm_steps) && f.tm_steps.length > 1);
    if (!tmFrames.length) return null;

    const firstSteps = tmFrames[0].tm_steps as TmStep[];
    const stepCount = firstSteps.length;
    const stride = Math.max(1, Math.ceil(tmFrames.length / 1000));
    const sampled = stride === 1 ? tmFrames : tmFrames.filter((_, i) => i % stride === 0 || i === tmFrames.length - 1);
    const maxRel = Math.max(...detail.frames.map((f) => f.rel_ms), 100);
    const scale = maxRel > 180000 ? 60000 : 1000;
    const xUnit = scale === 60000 ? 'min' : 's';
    const xs = (ms: number) => Math.round((ms / scale) * 10) / 10;
    const phases = buildPhaseAreas(detail, scale, p.isDark);
    const axis = baseAxisStyle(p);
    const tooltip = baseTooltipStyle(p);

    // 基线 R0：优先使用服务端预计算的 tmSummary.steps[i].r0，否则取 baseline 段均值
    const r0ByStep: (number | null)[] = Array.from({ length: stepCount }, (_, idx) => {
      const pre = tmSummary?.steps?.[idx]?.r0;
      if (pre && pre > 0) return pre;
      const baseVals: number[] = [];
      for (const f of tmFrames) {
        if (f.phase !== 'baseline') continue;
        const st = (f.tm_steps as TmStep[])[idx];
        if (st && st.rs !== null && st.rs > 0 && st.ok !== 0 && st.ok !== false) baseVals.push(st.rs);
      }
      return baseVals.length ? baseVals.reduce((a, b) => a + b, 0) / baseVals.length : null;
    });
    const canNorm = r0ByStep.some((v) => v !== null && v > 0);
    const useNorm = tmChartMode === 'norm' && canNorm;

    const series = Array.from({ length: stepCount }, (_, idx) => {
      const tempC = tmSummary?.steps?.[idx]?.temp_c ?? firstSteps[idx]?.t ?? 0;
      const color = TM_STEP_COLORS[idx % TM_STEP_COLORS.length];
      const r0 = r0ByStep[idx];
      const pts: [number, number | null][] = sampled.map((f) => {
        const st = (f.tm_steps as TmStep[])[idx];
        const ok = st && st.rs !== null && st.rs > 0 && st.ok !== 0 && st.ok !== false;
        if (!ok) return [xs(f.rel_ms), null];
        if (useNorm && r0 && r0 > 0) return [xs(f.rel_ms), Math.round((st.rs! / r0) * 1000) / 1000];
        return [xs(f.rel_ms), Math.round(st.rs! * 100) / 100];
      });
      return {
        name: `${tempC}°C`,
        type: 'line' as const,
        smooth: 0.2,
        showSymbol: false,
        connectNulls: false,
        itemStyle: { color },
        lineStyle: { width: 1.8, color },
        data: pts,
        ...(idx === 0 && phases.length > 1
          ? {
              markArea: {
                silent: true,
                label: {
                  show: phases.length <= 8,
                  position: 'insideTop' as const,
                  distance: 4,
                  color: p.muted,
                  fontSize: 10,
                },
                data: phases.map((ph) => [
                  { name: ph.name, xAxis: ph.pair[0], itemStyle: ph.itemStyle },
                  { xAxis: ph.pair[1] },
                ]),
              },
            }
          : {}),
      };
    });

    return {
      animation: false,
      backgroundColor: 'transparent',
      grid: { left: 48, right: 16, top: 22, bottom: 26 },
      tooltip: {
        ...tooltip,
        trigger: 'axis',
        axisPointer: { type: 'line', lineStyle: { color: p.cyan, width: 1, type: 'dashed' } },
        valueFormatter: (val) => (val === null || val === undefined ? '--' : useNorm ? `${Number(val).toFixed(3)}×` : `${Number(val).toFixed(2)} kΩ`),
      },
      dataZoom: [{ type: 'inside', xAxisIndex: 0, filterMode: 'none' }],
      xAxis: {
        type: 'value',
        min: 0,
        max: xs(maxRel),
        axisLine: { lineStyle: { color: p.line, width: 1 } },
        axisTick: { show: false },
        splitLine: { show: false },
        axisLabel: { ...axis.axisLabel, formatter: (v: number) => `${v}${xUnit}` },
      },
      yAxis: {
        type: 'value',
        scale: true,
        splitNumber: 4,
        axisLine: { show: false },
        axisTick: { show: false },
        splitLine: { lineStyle: { color: p.grid, type: 'dashed', width: 1 } },
        axisLabel: {
          color: p.muted,
          fontSize: 10,
          formatter: (v: number) => (useNorm ? `${v.toFixed(2)}×` : `${v}`),
        },
      },
      series,
    } as EChartsOption;
  }, [detail, p, tmChartMode, tmSummary]);

  useEffect(() => {
    if (externalBatches) setLabelBatches(externalBatches);
  }, [externalBatches]);

  const navIdx = useMemo(
    () => (sampleId !== null && sampleIds ? sampleIds.indexOf(sampleId) : -1),
    [sampleId, sampleIds],
  );
  const prevId = navIdx > 0 && sampleIds ? sampleIds[navIdx - 1] : null;
  const nextId = navIdx >= 0 && sampleIds && navIdx + 1 < sampleIds.length ? sampleIds[navIdx + 1] : null;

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

  const clearStagedPhotos = useCallback(() => {
    setStagedPhotos((prev) => {
      for (const item of prev) URL.revokeObjectURL(item.previewUrl);
      return [];
    });
  }, []);

  const closePhotoModal = useCallback(() => {
    if (photoUploading) return;
    setPhotoModalOpen(false);
    setModalDragOver(false);
    modalDragDepthRef.current = 0;
    clearStagedPhotos();
  }, [clearStagedPhotos, photoUploading]);

  useEffect(() => {
    setEditingNote(false);
    setEditingLabels(false);
    setNoteDraft('');
    setPhotoModalOpen(false);
    setPhotoDragOver(false);
    photoDragDepthRef.current = 0;
    clearStagedPhotos();
    if (sampleId === null) {
      setDetail(null);
      return;
    }
    void load(sampleId);
  }, [sampleId, load, clearStagedPhotos]);

  useEffect(() => {
    if (!editingNote) {
      setNoteDraft(detail?.item.note ?? '');
    }
  }, [detail?.item.note, editingNote]);

  useEffect(() => {
    if (sampleId === null) return;
    const prevOverflow = document.body.style.overflow;
    document.body.style.overflow = 'hidden';
    const onKey = (e: KeyboardEvent) => {
      const tag = (e.target as HTMLElement | null)?.tagName;
      const inInput = tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT';
      if (e.key === 'ArrowLeft' && !inInput && !photoModalOpen && !lightboxPhoto && prevId !== null && onSelectSample) {
        e.preventDefault();
        onSelectSample(prevId);
        return;
      }
      if (e.key === 'ArrowRight' && !inInput && !photoModalOpen && !lightboxPhoto && nextId !== null && onSelectSample) {
        e.preventDefault();
        onSelectSample(nextId);
        return;
      }
      if (e.key !== 'Escape') return;
      if (lightboxPhoto) {
        setLightboxPhoto(null);
        return;
      }
      if (photoModalOpen) {
        closePhotoModal();
        return;
      }
      if (editingLabels) {
        setEditingLabels(false);
        return;
      }
      if (editingNote) {
        setEditingNote(false);
        setNoteDraft(detail?.item.note ?? '');
        return;
      }
      onClose();
    };
    window.addEventListener('keydown', onKey);
    return () => {
      document.body.style.overflow = prevOverflow;
      window.removeEventListener('keydown', onKey);
    };
  }, [
    sampleId, onClose, lightboxPhoto, photoModalOpen, closePhotoModal,
    editingLabels, editingNote, detail?.item.note, prevId, nextId, onSelectSample,
  ]);

  const patchQc = useCallback(
    async (status: 'verified' | 'rejected') => {
      if (!detail) return;
      const ok = await ensureToken();
      if (!ok) return;
      setBusy(status);
      try {
        await apiSend('PATCH', `/samples/${detail.item.id}`, { qc_status: status });
        clearAnalyticsCache();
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

  const openNoteEditor = useCallback(() => {
    setNoteDraft(detail?.item.note ?? '');
    setEditingNote(true);
    window.requestAnimationFrame(() => {
      noteCardRef.current?.scrollIntoView({ behavior: 'smooth', block: 'center' });
      window.setTimeout(() => {
        const el = noteInputRef.current;
        if (el) {
          el.focus();
          el.setSelectionRange(el.value.length, el.value.length);
        }
      }, 120);
    });
  }, [detail?.item.note]);

  const saveNote = useCallback(async () => {
    if (!detail) return;
    const ok = await ensureToken();
    if (!ok) return;
    setSavingNote(true);
    const cleaned = noteDraft.trim();
    try {
      await apiSend('PATCH', `/samples/${detail.item.id}`, { note: cleaned });
      setDetail((prev) =>
        prev ? { ...prev, item: { ...prev.item, note: cleaned || null } } : prev,
      );
      setEditingNote(false);
      toast.success(cleaned ? '备注已保存' : '备注已清空', detail.item.sample_code);
      onChanged?.();
    } catch (err) {
      toast.error('保存备注失败', (err as Error).message);
    } finally {
      setSavingNote(false);
    }
  }, [detail, ensureToken, noteDraft, onChanged, toast]);

  const openLabelEditor = useCallback(() => {
    if (!detail) return;
    const item = detail.item;
    const hrs = item.storage_hours;
    const useDays = hrs === null || hrs === undefined || hrs >= 24;
    const storageVal =
      hrs === null || hrs === undefined
        ? ''
        : useDays
          ? String(Math.round((hrs / 24) * 10) / 10)
          : String(Math.round(hrs * 10) / 10);
    setLabelDraft({
      batch_id: item.batch_id,
      freshness_level: item.freshness_level,
      edibility: item.edibility || 'na',
      storage_val: storageVal,
      storage_unit: useDays ? 'days' : 'hours',
      sensory_score: item.sensory_score ? String(item.sensory_score) : '',
    });
    setEditingLabels(true);
    if (labelBatches.length === 0) {
      void apiGet<BatchList>('/batches')
        .then((res) => setLabelBatches(res.items))
        .catch(() => {});
    }
    window.requestAnimationFrame(() => {
      labelCardRef.current?.scrollIntoView({ behavior: 'smooth', block: 'center' });
    });
  }, [detail, labelBatches.length]);

  const saveLabels = useCallback(async () => {
    if (!detail) return;
    const ok = await ensureToken();
    if (!ok) return;
    setSavingLabels(true);
    try {
      const rawStorage = labelDraft.storage_val.trim();
      const parsedStorage = rawStorage ? Number(rawStorage) : null;
      const storageHours =
        parsedStorage !== null && Number.isFinite(parsedStorage) && parsedStorage >= 0
          ? Math.round((labelDraft.storage_unit === 'days' ? parsedStorage * 24 : parsedStorage) * 10) / 10
          : null;
      const parsedScore = labelDraft.sensory_score ? Number(labelDraft.sensory_score) : null;

      await apiSend('PATCH', `/samples/${detail.item.id}`, {
        batch_id: labelDraft.batch_id || detail.item.batch_id,
        freshness_level: labelDraft.freshness_level,
        edibility: labelDraft.edibility,
        storage_hours: storageHours,
        sensory_score: parsedScore,
      });
      clearAnalyticsCache();
      setEditingLabels(false);
      toast.success('标注与归类已更新', detail.item.sample_code);
      await load(detail.item.id);
      onChanged?.();
    } catch (err) {
      toast.error('保存标注失败', (err as Error).message);
    } finally {
      setSavingLabels(false);
    }
  }, [detail, ensureToken, labelDraft, load, onChanged, toast]);

  const remove = useCallback(async () => {
    if (!detail) return;
    const ok = await ensureToken();
    if (!ok) return;
    if (!window.confirm(`确认删除样本 ${detail.item.sample_code} 及其全部时序帧？此操作不可恢复。`)) return;
    setBusy('delete');
    try {
      await apiSend('DELETE', `/samples/${detail.item.id}`);
      clearAnalyticsCache();
      toast.success('样本已删除', detail.item.sample_code);
      onChanged?.();
      onClose();
    } catch (err) {
      toast.error('删除失败', (err as Error).message);
    } finally {
      setBusy(null);
    }
  }, [detail, ensureToken, onChanged, onClose, toast]);

  const handlePhotoFiles = useCallback(
    async (files: FileList | File[] | null, captions?: string[]) => {
      if (!files || !detail) return;
      const list = Array.from(files).filter((f) => f.type.startsWith('image/'));
      if (!list.length) {
        toast.error('未检测到图片文件', '请拖入或选择 JPG / PNG / WebP / GIF 格式图片');
        return;
      }
      const ok = await ensureToken();
      if (!ok) return;
      setPhotoUploading(true);
      let uploaded = 0;
      try {
        for (let i = 0; i < list.length; i += 1) {
          const file = list[i];
          const { dataUrl, mime } = await fileToUploadDataUrl(file);
          const caption = captions?.[i]?.trim() || undefined;
          await apiSend('POST', `/samples/${detail.item.id}/photos`, {
            data_url: dataUrl,
            mime,
            filename: file.name || `photo_${Date.now()}_${i + 1}.png`,
            caption,
          });
          uploaded += 1;
        }
        if (uploaded > 0) {
          toast.success(`已上传 ${uploaded} 张实测照片`, detail.item.sample_code);
          await load(detail.item.id);
        }
      } catch (err) {
        toast.error('上传照片失败', (err as Error).message);
      } finally {
        setPhotoUploading(false);
        if (fileInputRef.current) fileInputRef.current.value = '';
      }
    },
    [detail, ensureToken, load, toast],
  );

  const stagePhotoFiles = useCallback(
    (files: FileList | File[] | null) => {
      if (!files) return;
      const valid = Array.from(files).filter((f) => f.type.startsWith('image/'));
      if (!valid.length) {
        toast.error('未检测到图片文件', '请拖入或选择 JPG / PNG / WebP / GIF 图片');
        return;
      }
      setStagedPhotos((prev) => {
        const remain = Math.max(0, 20 - prev.length);
        const toAdd = valid.slice(0, remain).map((file, idx) => ({
          id: `${Date.now()}_${idx}_${Math.random().toString(36).slice(2, 7)}`,
          file,
          previewUrl: URL.createObjectURL(file),
          caption: '',
        }));
        return [...prev, ...toAdd];
      });
    },
    [toast],
  );

  const uploadStagedPhotos = useCallback(async () => {
    if (!stagedPhotos.length) return;
    await handlePhotoFiles(
      stagedPhotos.map((item) => item.file),
      stagedPhotos.map((item) => item.caption),
    );
    clearStagedPhotos();
    setPhotoModalOpen(false);
  }, [stagedPhotos, handlePhotoFiles, clearStagedPhotos]);

  useEffect(() => {
    if (!photoModalOpen) return;
    const onPaste = (e: ClipboardEvent) => {
      const target = e.target as HTMLElement | null;
      if (target && (target.tagName === 'INPUT' || target.tagName === 'TEXTAREA')) return;
      const items = e.clipboardData?.items;
      if (!items) return;
      const imgs: File[] = [];
      for (const item of Array.from(items)) {
        if (item.kind === 'file' && item.type.startsWith('image/')) {
          const f = item.getAsFile();
          if (f) imgs.push(f);
        }
      }
      if (imgs.length > 0) {
        e.preventDefault();
        stagePhotoFiles(imgs);
      }
    };
    window.addEventListener('paste', onPaste);
    return () => window.removeEventListener('paste', onPaste);
  }, [photoModalOpen, stagePhotoFiles]);

  const removePhoto = useCallback(
    async (photo: SamplePhoto) => {
      if (!detail) return;
      const ok = await ensureToken();
      if (!ok) return;
      if (!window.confirm('确认删除这张实测照片？')) return;
      setDeletingPhotoId(photo.id);
      try {
        await apiSend('DELETE', `/samples/${detail.item.id}/photos/${photo.id}`);
        if (lightboxPhoto?.id === photo.id) setLightboxPhoto(null);
        toast.success('照片已删除');
        await load(detail.item.id);
      } catch (err) {
        toast.error('删除照片失败', (err as Error).message);
      } finally {
        setDeletingPhotoId(null);
      }
    },
    [detail, ensureToken, lightboxPhoto, load, toast],
  );

  const uploadCsvFiles = useCallback(
    async (files: FileList | File[]) => {
      if (!detail) return;
      const list = Array.from(files).filter((f) => {
        if (f.size <= 0) return false;
        const okExt = f.name.toLowerCase().endsWith('.csv') || f.type === 'text/csv';
        return okExt;
      });
      if (!list.length) {
        toast.info('请选择 .csv 格式的数据文件');
        return;
      }
      const ok = await ensureToken();
      if (!ok) return;
      setCsvUploading(true);
      try {
        for (const f of list) {
          const text = await f.text();
          await apiSend('POST', `/samples/${detail.item.id}/csv`, {
            filename: f.name,
            data_text: text,
          });
        }
        toast.success(`已上传 ${list.length} 份 CSV 文件`);
        await load(detail.item.id);
      } catch (err) {
        toast.error('上传 CSV 失败', (err as Error).message);
      } finally {
        setCsvUploading(false);
        if (csvInputRef.current) csvInputRef.current.value = '';
      }
    },
    [detail, ensureToken, load, toast],
  );

  const removeCsvFile = useCallback(
    async (file: SampleCsvFile) => {
      if (!detail) return;
      const ok = await ensureToken();
      if (!ok) return;
      if (!window.confirm(`确认删除 CSV 文件「${file.orig_name || file.filename}」？`)) return;
      setDeletingCsvId(file.id);
      try {
        await apiSend('DELETE', `/samples/${detail.item.id}/csv/${file.id}`);
        toast.success('CSV 文件已删除');
        await load(detail.item.id);
      } catch (err) {
        toast.error('删除 CSV 失败', (err as Error).message);
      } finally {
        setDeletingCsvId(null);
      }
    },
    [detail, ensureToken, load, toast],
  );

  if (sampleId === null) return null;

  const s = detail && detail.item.id === sampleId ? detail.item : null;
  const frames = s ? (detail?.frames ?? []) : [];
  const photos = extractSamplePhotos(s?.extra_features_json);
  const csvFiles = extractSampleCsvFiles(s?.extra_features_json);
  const recordMeta = extractRecordMeta(s?.extra_features_json);
  const phaseCounts = frames.reduce<Record<string, number>>((acc, f) => {
    acc[f.phase] = (acc[f.phase] ?? 0) + 1;
    return acc;
  }, {});
  const stageBadges = recordMeta.stages.length > 0
    ? recordMeta.stages.map((st, idx) => ({
        key: `${idx}-${st.name}`,
        label: st.name,
        phase: st.phase,
        count: st.frames ?? frames.filter((f) => f.rel_ms >= st.start_ms && f.rel_ms <= st.end_ms).length,
      }))
    : (['baseline', 'exposure', 'recovery'] as const)
        .filter((ph) => (phaseCounts[ph] ?? 0) > 0)
        .map((ph) => ({
          key: ph,
          label: PHASE_LABEL[ph],
          phase: ph,
          count: phaseCounts[ph] ?? 0,
        }));
  const envDisplay = s ? formatBatchEnv(s) : '';

  // 三阶段动态摘要：基线 R0 -> 暴露最低 Rs (Rs/R0) -> 恢复终值 (恢复比例) + CO2 峰值
  const stageSummary = useMemo(() => {
    if (!s || !frames.length) return null;
    const baseFrames = frames.filter((f) => f.phase === 'baseline' && f.gas_kohm !== null);
    const expFrames = frames.filter((f) => f.phase === 'exposure' && f.gas_kohm !== null);
    const recFrames = frames.filter((f) => f.phase === 'recovery' && f.gas_kohm !== null);
    const r0 = s.r0_gas_kohm ?? (baseFrames.length ? baseFrames.reduce((a, b) => a + (b.gas_kohm ?? 0), 0) / baseFrames.length : null);
    const expMin = expFrames.length
      ? Math.min(...expFrames.map((f) => f.gas_kohm as number))
      : s.gas_kohm_min;
    const ratio = r0 && expMin !== null && r0 > 0 ? expMin / r0 : s.gas_ratio_min;
    const dropPct = ratio !== null ? Math.round((1 - ratio) * 100) : null;
    const recEnd = recFrames.length ? (recFrames[recFrames.length - 1].gas_kohm as number) : null;
    const recPct =
      r0 !== null && expMin !== null && recEnd !== null && r0 - expMin > 0.5
        ? Math.max(0, Math.min(120, Math.round(((recEnd - expMin) / (r0 - expMin)) * 100)))
        : null;
    const baseCo2 = frames.find((f) => f.co2_ppm !== null)?.co2_ppm ?? null;
    const co2Delta = baseCo2 !== null && s.co2_ppm_max !== null ? Math.round(s.co2_ppm_max - baseCo2) : null;
    return { r0, expMin, ratio, dropPct, recEnd, recPct, co2Max: s.co2_ppm_max, co2Delta };
  }, [s, frames]);

  const drawerContent = (
    <div className="fixed inset-0 z-[90] flex justify-end">
      {/* 全屏毛玻璃遮罩，通过 Portal 挂在 body 上彻底覆盖导航栏与页脚 */}
      <div
        className="absolute inset-0 bg-black/45 backdrop-blur-[4px] transition-opacity"
        onClick={onClose}
      />

      <aside className="relative flex h-full w-full max-w-[780px] animate-slide-in flex-col border-l border-line/[0.1] bg-panel shadow-[0_24px_80px_-16px_rgba(0,0,0,0.45)]">
        {/* 顶部标题栏 */}
        <div className="flex items-start justify-between gap-4 border-b border-line/[0.08] px-6 py-4">
          <div className="flex min-w-0 items-start gap-3">
            <span className="mt-0.5 flex h-9 w-9 shrink-0 items-center justify-center rounded-xl border border-emerald/25 bg-emerald/10 text-emerald">
              <Activity size={17} />
            </span>
            <div className="min-w-0">
              <div className="flex items-center gap-2 text-[11px] text-faint">
                <Database size={11} />
                <span className="tnum">ds_samples #{sampleId}</span>
                {s?.food_sub_name ? (
                  <span className="font-medium text-ink/80">· {s.food_sub_name}</span>
                ) : null}
                {s?.storage_hours !== null && s?.storage_hours !== undefined ? (
                  <span className="tnum text-muted">· 存放 {fmtStorageHours(s.storage_hours)}</span>
                ) : null}
                {s ? <span className="tnum text-faint/75">· {s.source_client}</span> : null}
              </div>
              <div className="mt-0.5 truncate text-[15.5px] font-semibold tracking-[-0.015em] text-ink">
                {s ? s.sample_code : '读取样本详情…'}
              </div>
              {s ? (
                <div className="mt-2 flex flex-wrap items-center gap-1.5">
                  <Badge className={FRESHNESS_TONE[s.freshness_level]}>{FRESHNESS_LABEL[s.freshness_level]}</Badge>
                  <Badge className={QC_TONE[s.qc_status]} dot dotClass={QC_DOT[s.qc_status]}>{QC_LABEL[s.qc_status]}</Badge>
                  <Badge className={SPLIT_TONE[s.dataset_split]}>{SPLIT_LABEL[s.dataset_split]}</Badge>
                  <Badge>{CATEGORY_LABEL[s.food_category]}</Badge>
                  {envDisplay ? (
                    <Badge className="border-line/[0.1] bg-line/[0.03] text-muted">
                      <Thermometer size={10} className="opacity-75" />
                      {envDisplay}
                    </Badge>
                  ) : null}
                  {recordMeta.mode ? (
                    <Badge>
                      {recordMeta.mode === 'single'
                        ? '单阶段'
                        : recordMeta.mode === 'multi'
                          ? `多阶段 · ${recordMeta.stages.length}段`
                          : '三阶段'}
                    </Badge>
                  ) : null}
                  <Badge className="border-line/[0.1] bg-line/[0.03] text-muted">
                    <Flame size={10} className="opacity-75" />
                    {formatHeaterProfile(s.heater_profile)}
                  </Badge>
                  <Badge className="tnum border-line/[0.12] bg-line/[0.04] text-ink/85">
                    <CalendarDays size={10} className="text-muted" />
                    {fmtDateCn(s.started_at, true)}
                  </Badge>
                  <button
                    type="button"
                    onClick={openLabelEditor}
                    title="修改新鲜度、可食用性、存放时长、感官评分或归属批次"
                    className={`inline-flex h-[22px] items-center gap-1 rounded-full border px-2 text-[10.5px] font-medium transition ${
                      editingLabels
                        ? 'border-cyan/50 bg-cyan/[0.14] text-cyan'
                        : 'border-line/[0.16] bg-line/[0.04] text-muted hover:border-cyan/45 hover:bg-cyan/[0.08] hover:text-cyan'
                    }`}
                  >
                    <SlidersHorizontal size={10} />
                    编辑标注
                  </button>
                  <button
                    type="button"
                    onClick={openNoteEditor}
                    title={s.note ? `备注：${s.note}` : '点击添加样本备注'}
                    className={
                      s.note
                        ? 'inline-flex h-[22px] items-center gap-1 rounded-full border border-amber/30 bg-amber/[0.09] px-2 text-[10.5px] font-medium text-amber transition hover:border-amber/55 hover:bg-amber/[0.16]'
                        : 'inline-flex h-[22px] items-center gap-1 rounded-full border border-dashed border-line/[0.2] bg-transparent px-2 text-[10.5px] text-muted transition hover:border-emerald/45 hover:bg-emerald/[0.06] hover:text-emerald'
                    }
                  >
                    <PencilLine size={10} />
                    {s.note ? '已备注' : '添加备注'}
                  </button>
                </div>
              ) : null}
            </div>
          </div>

          <div className="flex shrink-0 items-center gap-1.5">
            {sampleIds && sampleIds.length > 1 && onSelectSample ? (
              <div className="mr-1 inline-flex items-center rounded-full border border-line/[0.1] bg-line/[0.03] p-0.5">
                <button
                  type="button"
                  disabled={prevId === null}
                  onClick={() => prevId !== null && onSelectSample(prevId)}
                  title="上一条（键盘 ←）"
                  aria-label="上一条样本"
                  className="flex h-7 w-7 items-center justify-center rounded-full text-muted transition hover:bg-line/[0.08] hover:text-ink disabled:opacity-30"
                >
                  <ChevronLeft size={14} />
                </button>
                <span className="tnum px-1.5 text-[10.5px] text-faint">
                  {navIdx >= 0 ? `${navIdx + 1}/${sampleIds.length}` : `--/${sampleIds.length}`}
                </span>
                <button
                  type="button"
                  disabled={nextId === null}
                  onClick={() => nextId !== null && onSelectSample(nextId)}
                  title="下一条（键盘 →）"
                  aria-label="下一条样本"
                  className="flex h-7 w-7 items-center justify-center rounded-full text-muted transition hover:bg-line/[0.08] hover:text-ink disabled:opacity-30"
                >
                  <ChevronRight size={14} />
                </button>
              </div>
            ) : null}
            <button
              type="button"
              onClick={onClose}
              className="btn h-8 w-8 shrink-0 rounded-full px-0"
              aria-label="关闭"
            >
              <X size={15} />
            </button>
          </div>
        </div>

        {/* 滚动内容区 */}
        <div className="flex-1 overflow-y-auto bg-canvas/35">
          {loading ? <Loading label="加载样本与帧序列…" height={300} /> : null}
          {error ? (
            <div className="p-5">
              <ErrorNote message={error} onRetry={() => void load(sampleId)} />
            </div>
          ) : null}

          {s && !loading ? (
            <div className="space-y-4 p-5 sm:p-6">
              {/* 多通道同步波形卡片 */}
              <div className="card overflow-hidden" style={{ padding: 0 }}>
                <div className="flex flex-wrap items-center justify-between gap-2 border-b border-line/[0.07] px-4 py-3">
                  <div className="flex items-center gap-2 text-[12.5px] font-semibold text-ink">
                    <span className="flex h-6 w-6 items-center justify-center rounded-lg bg-emerald/12 text-emerald">
                      <Activity size={13} />
                    </span>
                    多通道同步波形
                    <span className="chip tnum h-5 px-2 text-[10px]">{frames.length} 帧</span>
                  </div>
                  <div className="flex flex-wrap items-center gap-2.5">
                    {stageBadges.map((sb) => (
                      <span key={sb.key} className="flex items-center gap-1.5 text-[10.5px] text-muted">
                        <span
                          className="h-2 w-2.5 rounded-[3px]"
                          style={{ background: PHASE_SWATCH[sb.phase] ?? PHASE_SWATCH.exposure }}
                        />
                        {sb.label}
                        <span className="tnum text-faint">{sb.count}</span>
                      </span>
                    ))}
                  </div>
                </div>

                <div className="flex flex-wrap items-center gap-x-4 gap-y-1 border-b border-line/[0.05] bg-line/[0.02] px-4 py-2">
                  {[
                    { c: 'text-emerald', t: 'Rs kΩ', icon: Flame },
                    { c: 'text-cyan', t: 'CO₂ ppm', icon: Wind },
                    { c: 'text-amber', t: '温度 °C', icon: Thermometer },
                    { c: 'text-violet', t: '湿度 %RH', icon: Sparkles },
                  ].map((ch) => (
                    <span key={ch.t} className="inline-flex items-center gap-1.5">
                      <span className={`h-[2.5px] w-3.5 rounded-full bg-current ${ch.c}`} />
                      <span className="tnum text-[10.5px] text-muted">{ch.t}</span>
                    </span>
                  ))}
                  <span className="ml-auto text-[10px] text-faint">
                    滚轮缩放 · {stageBadges.length > 1 ? '底色区分各阶段' : '单阶段连续曲线'}
                  </span>
                </div>

                {stageSummary ? (
                  <div className="grid grid-cols-2 gap-2 border-b border-line/[0.06] bg-line/[0.015] px-4 py-2.5 sm:grid-cols-4">
                    <div>
                      <div className="text-[10px] text-faint">基线 R0</div>
                      <div className="tnum mt-0.5 text-[12.5px] font-semibold text-ink">
                        {fmtNum(stageSummary.r0, 1)} <span className="text-[10px] font-normal text-faint">kΩ</span>
                      </div>
                    </div>
                    <div>
                      <div className="text-[10px] text-faint">最低响应 Rs/R0</div>
                      <div className="tnum mt-0.5 text-[12.5px] font-semibold text-emerald">
                        {stageSummary.ratio !== null ? `${fmtNum(stageSummary.ratio, 2)}×` : '--'}
                        {stageSummary.dropPct !== null && stageSummary.dropPct > 0 ? (
                          <span className="ml-1 text-[10px] font-medium text-amber">-{stageSummary.dropPct}%</span>
                        ) : null}
                      </div>
                    </div>
                    <div>
                      <div className="text-[10px] text-faint">CO₂ 峰值</div>
                      <div className="tnum mt-0.5 text-[12.5px] font-semibold text-cyan">
                        {fmtNum(stageSummary.co2Max, 0)} <span className="text-[10px] font-normal text-faint">ppm</span>
                        {stageSummary.co2Delta !== null && stageSummary.co2Delta > 20 ? (
                          <span className="ml-1 text-[10px] font-normal text-muted">+{stageSummary.co2Delta}</span>
                        ) : null}
                      </div>
                    </div>
                    <div>
                      <div className="text-[10px] text-faint">恢复终值</div>
                      <div className="tnum mt-0.5 text-[12.5px] font-semibold text-ink">
                        {stageSummary.recEnd !== null ? (
                          <>
                            {fmtNum(stageSummary.recEnd, 1)} <span className="text-[10px] font-normal text-faint">kΩ</span>
                            {stageSummary.recPct !== null ? (
                              <span className="ml-1 text-[10px] font-medium text-emerald">{stageSummary.recPct}%</span>
                            ) : null}
                          </>
                        ) : (
                          <span className="text-faint">--</span>
                        )}
                      </div>
                    </div>
                  </div>
                ) : null}

                {option ? (
                  <div className="px-2 pb-2 pt-1">
                    <EChart option={option} height={400} />
                  </div>
                ) : (
                  <div className="px-4 py-12 text-center text-[12px] text-faint">该样本没有时序帧记录</div>
                )}
              </div>

              {/* 多步温度调制（TM）指纹卡片：仅多温阶样本自动展示 */}
              {tmWaveOption ? (
                <div className="card overflow-hidden" style={{ padding: 0 }}>
                  <div className="flex flex-wrap items-center justify-between gap-2 border-b border-line/[0.07] px-4 py-3">
                    <div className="flex items-center gap-2 text-[12.5px] font-semibold text-ink">
                      <span className="flex h-6 w-6 items-center justify-center rounded-lg bg-violet/12 text-violet">
                        <Flame size={13} />
                      </span>
                      温度调制指纹（TM 多温阶响应）
                      {tmSummary ? (
                        <span className="chip tnum h-5 px-2 text-[10px]">
                          {tmSummary.step_count} 温阶 · {tmSummary.tm_frames} 帧
                        </span>
                      ) : null}
                    </div>
                    <div className="flex items-center gap-2">
                      {tmSummary && tmSummary.ratio_shift !== null ? (
                        <span
                          className="tnum rounded-full border border-violet/25 bg-violet/[0.08] px-2 py-0.5 text-[10.5px] font-medium text-violet"
                          title="低/高温阶阻值比在暴露段相对基线的谱型偏移（与绝对湿度漂移解耦）"
                        >
                          谱型偏移 {tmSummary.ratio_shift >= 0 ? '+' : ''}
                          {(tmSummary.ratio_shift * 100).toFixed(1)}%
                        </span>
                      ) : null}
                      <div className="inline-flex rounded-lg border border-line/[0.1] bg-line/[0.03] p-0.5">
                        <button
                          type="button"
                          onClick={() => setTmChartMode('norm')}
                          className={`h-6 rounded-md px-2 text-[10.5px] font-medium transition ${
                            tmChartMode === 'norm' ? 'bg-panel text-ink shadow-sm' : 'text-muted hover:text-ink'
                          }`}
                        >
                          Rs/R0
                        </button>
                        <button
                          type="button"
                          onClick={() => setTmChartMode('raw')}
                          className={`h-6 rounded-md px-2 text-[10.5px] font-medium transition ${
                            tmChartMode === 'raw' ? 'bg-panel text-ink shadow-sm' : 'text-muted hover:text-ink'
                          }`}
                        >
                          原始 kΩ
                        </button>
                      </div>
                    </div>
                  </div>

                  {tmSummary && tmSummary.steps.length > 0 ? (
                    <div className="flex flex-wrap items-center gap-x-4 gap-y-1 border-b border-line/[0.05] bg-line/[0.02] px-4 py-2">
                      {tmSummary.steps.map((st, idx) => (
                        <span key={st.step_idx} className="inline-flex items-center gap-1.5">
                          <span
                            className="h-[2.5px] w-3.5 rounded-full"
                            style={{ background: TM_STEP_COLORS[idx % TM_STEP_COLORS.length] }}
                          />
                          <span className="tnum text-[10.5px] text-muted">{st.temp_c}°C</span>
                        </span>
                      ))}
                      <span className="ml-auto text-[10px] text-faint">
                        滚轮缩放 · 不同温度对醇/酯/胺选择性差异形成化学指纹
                      </span>
                    </div>
                  ) : null}

                  <div className="px-2 pb-2 pt-1">
                    <EChart option={tmWaveOption} height={230} />
                  </div>

                  {tmSummary && tmSummary.steps.length > 0 ? (
                    <div className="overflow-x-auto border-t border-line/[0.06] bg-line/[0.015]">
                      <table className="w-full border-collapse text-[11px]">
                        <thead>
                          <tr className="border-b border-line/[0.06] text-[10px] text-faint">
                            <th className="px-4 py-1.5 text-left font-medium">温阶</th>
                            <th className="px-2 py-1.5 text-right font-medium">基线 R0</th>
                            <th className="px-2 py-1.5 text-right font-medium">最低 Rs</th>
                            <th className="px-2 py-1.5 text-right font-medium">最低 Rs/R0</th>
                            <th className="px-2 py-1.5 text-right font-medium">暴露斜率</th>
                            <th className="px-4 py-1.5 text-right font-medium">恢复终值</th>
                          </tr>
                        </thead>
                        <tbody>
                          {tmSummary.steps.map((st, idx) => {
                            const dropPct =
                              st.ratio_min !== null && st.ratio_min < 0.995
                                ? Math.round((1 - st.ratio_min) * 100)
                                : null;
                            return (
                              <tr key={st.step_idx} className="border-b border-line/[0.04] last:border-b-0">
                                <td className="px-4 py-1.5">
                                  <span className="inline-flex items-center gap-1.5 font-medium text-ink">
                                    <span
                                      className="h-2 w-2 rounded-full"
                                      style={{ background: TM_STEP_COLORS[idx % TM_STEP_COLORS.length] }}
                                    />
                                    <span className="tnum">{st.temp_c}°C</span>
                                    {st.dur_ms ? <span className="tnum text-[10px] text-faint">{st.dur_ms}ms</span> : null}
                                  </span>
                                </td>
                                <td className="tnum px-2 py-1.5 text-right text-muted">
                                  {st.r0 !== null ? `${fmtNum(st.r0, 1)} kΩ` : '--'}
                                </td>
                                <td className="tnum px-2 py-1.5 text-right text-ink">
                                  {st.min !== null ? `${fmtNum(st.min, 1)} kΩ` : '--'}
                                </td>
                                <td className="tnum px-2 py-1.5 text-right font-semibold text-emerald">
                                  {st.ratio_min !== null ? `${fmtNum(st.ratio_min, 3)}×` : '--'}
                                  {dropPct !== null && dropPct > 0 ? (
                                    <span className="ml-1 text-[9.5px] font-medium text-amber">-{dropPct}%</span>
                                  ) : null}
                                </td>
                                <td className="tnum px-2 py-1.5 text-right text-muted">
                                  {st.slope !== null ? `${fmtNum(st.slope, 3)} kΩ/s` : '--'}
                                </td>
                                <td className="tnum px-4 py-1.5 text-right text-muted">
                                  {st.rec_end !== null ? `${fmtNum(st.rec_end, 1)} kΩ` : '--'}
                                </td>
                              </tr>
                            );
                          })}
                        </tbody>
                      </table>
                    </div>
                  ) : null}
                </div>
              ) : null}

              {/* 在线修改标注与归属批次（点击顶部「编辑标注」展开） */}
              {editingLabels ? (
                <div ref={labelCardRef} className="card border-cyan/30 bg-cyan/[0.02] p-4">
                  <div className="mb-3 flex items-center justify-between gap-2">
                    <div className="flex items-center gap-2 text-[12px] font-semibold text-ink">
                      <span className="flex h-6 w-6 items-center justify-center rounded-lg border border-cyan/25 bg-cyan/10 text-cyan">
                        <SlidersHorizontal size={12} />
                      </span>
                      编辑标注与归属批次
                    </div>
                    <button
                      type="button"
                      disabled={savingLabels}
                      onClick={() => setEditingLabels(false)}
                      className="text-[11px] text-faint transition hover:text-ink"
                    >
                      收起
                    </button>
                  </div>

                  <div className="grid gap-3 sm:grid-cols-2">
                    {labelBatches.length > 0 ? (
                      <label className="block space-y-1 sm:col-span-2">
                        <span className="label-xs">所属物理批次</span>
                        <select
                          className="field"
                          value={labelDraft.batch_id}
                          onChange={(e) => setLabelDraft((d) => ({ ...d, batch_id: Number(e.target.value) }))}
                        >
                          {labelBatches.map((b) => (
                            <option key={b.id} value={b.id}>
                              {b.food_sub_name || CATEGORY_LABEL[b.food_category]} · {b.batch_code}
                            </option>
                          ))}
                        </select>
                      </label>
                    ) : null}

                    <label className="block space-y-1">
                      <span className="label-xs">新鲜度（自动联动可食用性）</span>
                      <select
                        className="field"
                        value={labelDraft.freshness_level}
                        onChange={(e) => {
                          const lv = e.target.value as Freshness;
                          const autoEdib =
                            lv === 'fresh' ? 'edible'
                              : lv === 'sub_fresh' ? 'eat_soon'
                                : lv === 'spoiled' ? 'inedible' : 'na';
                          setLabelDraft((d) => ({ ...d, freshness_level: lv, edibility: autoEdib }));
                        }}
                      >
                        <option value="fresh">新鲜</option>
                        <option value="sub_fresh">次新鲜</option>
                        <option value="spoiled">腐败</option>
                        <option value="na">未标注 / 不适用</option>
                      </select>
                    </label>

                    <label className="block space-y-1">
                      <span className="label-xs">可食用性</span>
                      <select
                        className="field"
                        value={labelDraft.edibility}
                        onChange={(e) => setLabelDraft((d) => ({ ...d, edibility: e.target.value }))}
                      >
                        <option value="edible">可食用</option>
                        <option value="eat_soon">尽快食用</option>
                        <option value="inedible">不可食用</option>
                        <option value="na">不适用</option>
                      </select>
                    </label>

                    <label className="block space-y-1">
                      <span className="label-xs">存放时长</span>
                      <div className="flex gap-1.5">
                        <input
                          type="number"
                          min="0"
                          step="0.5"
                          placeholder="留空为未填"
                          value={labelDraft.storage_val}
                          onChange={(e) => setLabelDraft((d) => ({ ...d, storage_val: e.target.value }))}
                          className="field flex-1"
                        />
                        <select
                          className="field w-[72px] shrink-0"
                          value={labelDraft.storage_unit}
                          onChange={(e) => {
                            const nextUnit = e.target.value as 'days' | 'hours';
                            setLabelDraft((d) => {
                              if (!d.storage_val.trim() || d.storage_unit === nextUnit) {
                                return { ...d, storage_unit: nextUnit };
                              }
                              const num = Number(d.storage_val);
                              if (!Number.isFinite(num)) return { ...d, storage_unit: nextUnit };
                              const converted = nextUnit === 'days' ? num / 24 : num * 24;
                              return {
                                ...d,
                                storage_unit: nextUnit,
                                storage_val: String(Math.round(converted * 10) / 10),
                              };
                            });
                          }}
                        >
                          <option value="days">天</option>
                          <option value="hours">小时</option>
                        </select>
                      </div>
                    </label>

                    <label className="block space-y-1">
                      <span className="label-xs">感官评分</span>
                      <select
                        className="field"
                        value={labelDraft.sensory_score}
                        onChange={(e) => setLabelDraft((d) => ({ ...d, sensory_score: e.target.value }))}
                      >
                        <option value="">未评分</option>
                        <option value="5">5 分 · 极新鲜</option>
                        <option value="4">4 分 · 较新鲜</option>
                        <option value="3">3 分 · 一般 / 次新鲜</option>
                        <option value="2">2 分 · 较差</option>
                        <option value="1">1 分 · 腐败</option>
                      </select>
                    </label>
                  </div>

                  <div className="mt-3 flex items-center justify-end gap-2">
                    <button
                      type="button"
                      disabled={savingLabels}
                      onClick={() => setEditingLabels(false)}
                      className="btn h-7 rounded-lg px-2.5 text-[11.5px]"
                    >
                      取消
                    </button>
                    <button
                      type="button"
                      disabled={savingLabels}
                      onClick={() => void saveLabels()}
                      className="btn btn-primary h-7 rounded-lg px-3 text-[11.5px]"
                    >
                      {savingLabels ? <Loader2 size={12} className="animate-spin" /> : <Save size={12} />}
                      保存标注
                    </button>
                  </div>
                </div>
              ) : null}

              {/* 采集窗口 & 采集条件 */}
              <div className="grid gap-3.5 sm:grid-cols-2">
                <div className="card p-4">
                  <div className="mb-3 flex items-center gap-2 text-[12px] font-semibold text-ink">
                    <span className="flex h-6 w-6 items-center justify-center rounded-lg bg-cyan/12 text-cyan">
                      <Clock3 size={13} />
                    </span>
                    采集窗口
                  </div>
                  <KeyValue
                    columns={1}
                    items={[
                      { k: '开始', v: <span className="tnum">{fmtTime(s.started_at)}</span> },
                      { k: '结束', v: <span className="tnum">{fmtTime(s.ended_at)}</span> },
                      { k: '时长', v: <span className="tnum">{fmtDuration(s.started_at, s.ended_at)}</span> },
                      {
                        k: '存放时长',
                        v: (
                          <span className="tnum">
                            {s.storage_hours === null
                              ? '--'
                              : `${fmtStorageHours(s.storage_hours)} (${fmtNum(s.storage_hours, 1)} h)`}
                          </span>
                        ),
                      },
                      { k: '可食用性', v: <span>{EDIBILITY_LABEL[s.edibility] ?? '--'}</span> },
                      { k: '感官评分', v: <span className="tnum">{s.sensory_score ? `${s.sensory_score} / 5` : '--'}</span> },
                    ]}
                  />
                </div>

                <div className="card p-4">
                  <div className="mb-3 flex items-center gap-2 text-[12px] font-semibold text-ink">
                    <span className="flex h-6 w-6 items-center justify-center rounded-lg bg-violet/12 text-violet">
                      <Cpu size={13} />
                    </span>
                    采集条件
                  </div>
                  <KeyValue
                    columns={1}
                    items={[
                      {
                        k: '批次',
                        v: (
                          <Link className="text-cyan hover:underline" to={`/dataset?batch=${s.batch_id}`} onClick={onClose}>
                            {s.batch_code}
                          </Link>
                        ),
                      },
                      { k: '环境', v: <span className="tnum">{envDisplay || '--'}</span> },
                      { k: '设备', v: <span className="tnum">{s.device_id ?? '--'}</span> },
                      { k: '固件', v: <span className="tnum">{s.fw_version ?? '--'}</span> },
                      { k: '加热策略', v: <span className="tnum">{s.heater_profile}</span> },
                      { k: '风扇 PWM', v: <span className="tnum">{s.fan_pwm ?? '--'}</span> },
                    ]}
                  />
                </div>
              </div>

              {/* 样本备注（始终可查看与编辑） */}
              <div ref={noteCardRef} className="card p-4">
                <div className="mb-2.5 flex items-center justify-between gap-2">
                  <div className="flex items-center gap-2 text-[12px] font-semibold text-ink">
                    <span className="flex h-6 w-6 items-center justify-center rounded-lg border border-amber/25 bg-amber/10 text-amber">
                      <FileText size={13} />
                    </span>
                    样本备注
                  </div>
                  {!editingNote ? (
                    <button
                      type="button"
                      onClick={openNoteEditor}
                      className="inline-flex h-7 items-center gap-1.5 rounded-lg border border-line/[0.12] bg-line/[0.03] px-2.5 text-[11px] font-medium text-muted transition hover:border-emerald/45 hover:bg-emerald/[0.07] hover:text-emerald"
                    >
                      <PencilLine size={11} />
                      {s.note ? '编辑备注' : '添加备注'}
                    </button>
                  ) : (
                    <span className="text-[10.5px] text-faint">Ctrl + Enter 快捷保存</span>
                  )}
                </div>

                {editingNote ? (
                  <div className="space-y-2.5">
                    <textarea
                      ref={noteInputRef}
                      rows={3}
                      maxLength={4000}
                      value={noteDraft}
                      onChange={(e) => setNoteDraft(e.target.value)}
                      onKeyDown={(e) => {
                        if ((e.ctrlKey || e.metaKey) && e.key === 'Enter') {
                          e.preventDefault();
                          if (!savingNote) void saveNote();
                        }
                      }}
                      placeholder="记录实验条件、食材新鲜程度、气味变化、摆放位置或异常说明…"
                      className="field min-h-[82px] w-full resize-y py-2 text-[12.5px] leading-5"
                    />
                    <div className="flex items-center justify-between gap-2">
                      <span className="tnum text-[10.5px] text-faint">{noteDraft.length} / 4000</span>
                      <div className="flex items-center gap-2">
                        <button
                          type="button"
                          disabled={savingNote}
                          onClick={() => {
                            setEditingNote(false);
                            setNoteDraft(s.note ?? '');
                          }}
                          className="btn h-7 rounded-lg px-2.5 text-[11.5px]"
                        >
                          取消
                        </button>
                        <button
                          type="button"
                          disabled={savingNote}
                          onClick={() => void saveNote()}
                          className="btn btn-primary h-7 rounded-lg px-3 text-[11.5px]"
                        >
                          {savingNote ? <Loader2 size={12} className="animate-spin" /> : <Save size={12} />}
                          保存备注
                        </button>
                      </div>
                    </div>
                  </div>
                ) : s.note ? (
                  <p className="whitespace-pre-wrap rounded-xl border border-line/[0.06] bg-line/[0.02] px-3 py-2.5 text-[12.5px] leading-6 text-ink/90">
                    {s.note}
                  </p>
                ) : (
                  <button
                    type="button"
                    onClick={openNoteEditor}
                    className="flex w-full items-center justify-center gap-1.5 rounded-xl border border-dashed border-line/[0.14] bg-line/[0.02] px-4 py-4 text-[11.5px] text-muted transition hover:border-emerald/40 hover:bg-emerald/[0.03] hover:text-emerald"
                  >
                    <PencilLine size={13} />
                    暂无备注，点击添加实验记录、食材状态或异常说明
                  </button>
                )}
              </div>

              {/* 预计算特征 */}
              <div className="card p-4">
                <div className="mb-2.5 flex items-center justify-between">
                  <div className="flex items-center gap-2 text-[12px] font-semibold text-ink">
                    <span className="flex h-6 w-6 items-center justify-center rounded-lg bg-amber/12 text-amber">
                      <Sparkles size={13} />
                    </span>
                    预计算特征（服务端入库时自动提取）
                  </div>
                  <span className="chip tnum h-5 px-2 text-[10px]">ds_samples</span>
                </div>
                <div className="grid gap-x-6 sm:grid-cols-2">
                  <div>
                    <FeatureRow k="R0 基线均值" v={s.r0_gas_kohm} unit="kΩ" />
                    <FeatureRow k="Rs 均值" v={s.gas_kohm_mean} unit="kΩ" />
                    <FeatureRow k="Rs 最小值" v={s.gas_kohm_min} unit="kΩ" />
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
                <div className="mt-3 flex flex-wrap items-center gap-x-5 gap-y-1 border-t border-line/[0.06] pt-2.5 text-[11px] text-muted">
                  <span className="tnum">气压 {fmtNum(s.pressure_hpa_mean, 2)} hPa</span>
                  <span className="tnum">加热稳定占比 {fmtNum((s.heat_stable_ratio ?? 0) * 100, 1)}%</span>
                  <span className="tnum">总帧数 {s.frame_count}</span>
                </div>
              </div>

              {/* 实测照片卡片（支持直接拖入或弹窗拖拽/粘贴上传） */}
              <div
                className={`card relative p-4 transition-all ${
                  photoDragOver
                    ? 'border-emerald/70 bg-emerald/[0.05] ring-2 ring-emerald/25'
                    : ''
                }`}
                onDragEnter={(e) => {
                  e.preventDefault();
                  photoDragDepthRef.current += 1;
                  setPhotoDragOver(true);
                }}
                onDragOver={(e) => {
                  e.preventDefault();
                  e.dataTransfer.dropEffect = 'copy';
                }}
                onDragLeave={(e) => {
                  e.preventDefault();
                  photoDragDepthRef.current = Math.max(0, photoDragDepthRef.current - 1);
                  if (photoDragDepthRef.current === 0) setPhotoDragOver(false);
                }}
                onDrop={(e) => {
                  e.preventDefault();
                  photoDragDepthRef.current = 0;
                  setPhotoDragOver(false);
                  if (photoUploading) return;
                  if (e.dataTransfer.files && e.dataTransfer.files.length > 0) {
                    void handlePhotoFiles(e.dataTransfer.files);
                  }
                }}
              >
                {photoDragOver ? (
                  <div className="pointer-events-none absolute inset-2 z-20 flex flex-col items-center justify-center gap-1.5 rounded-xl border-2 border-dashed border-emerald bg-panel/90 text-center backdrop-blur-[2px]">
                    <Upload size={22} className="text-emerald" />
                    <span className="text-[12.5px] font-semibold text-emerald">松开鼠标，直接上传实测照片</span>
                    <span className="text-[10.5px] text-muted">支持一次拖入多张 JPG / PNG / WebP</span>
                  </div>
                ) : null}

                <div className="mb-3 flex items-center justify-between gap-2">
                  <div className="flex items-center gap-2 text-[12px] font-semibold text-ink">
                    <span className="flex h-6 w-6 items-center justify-center rounded-lg border border-cyan/25 bg-cyan/10 text-cyan">
                      <Camera size={13} />
                    </span>
                    实测照片
                    <span className="chip tnum h-5 px-2 text-[10px]">{photos.length}</span>
                    <span className="hidden text-[10.5px] font-normal text-faint sm:inline">支持直接拖入图片到此卡片</span>
                  </div>
                  <input
                    ref={fileInputRef}
                    type="file"
                    accept="image/*"
                    multiple
                    className="hidden"
                    onChange={(e) => {
                      if (photoModalOpen) {
                        stagePhotoFiles(e.target.files);
                        e.target.value = '';
                      } else {
                        void handlePhotoFiles(e.target.files);
                      }
                    }}
                  />
                  <button
                    type="button"
                    disabled={photoUploading}
                    onClick={() => setPhotoModalOpen(true)}
                    className="inline-flex h-7 items-center gap-1.5 rounded-lg border border-emerald/30 bg-emerald/[0.09] px-2.5 text-[11px] font-medium text-emerald transition hover:border-emerald/55 hover:bg-emerald/[0.16] disabled:opacity-50"
                  >
                    {photoUploading ? (
                      <Loader2 size={12} className="animate-spin" />
                    ) : (
                      <ImagePlus size={12} />
                    )}
                    {photoUploading ? '上传中…' : '上传照片'}
                  </button>
                </div>

                {photos.length === 0 ? (
                  <button
                    type="button"
                    onClick={() => setPhotoModalOpen(true)}
                    className="flex w-full flex-col items-center justify-center gap-1.5 rounded-xl border border-dashed border-line/[0.14] bg-line/[0.02] px-4 py-7 text-center transition hover:border-emerald/40 hover:bg-emerald/[0.03]"
                  >
                    <Upload size={18} className="text-faint" />
                    <span className="text-[11.5px] font-medium text-muted">直接拖入图片到此处，或点击弹窗上传 / Ctrl+V 粘贴</span>
                    <span className="text-[10.5px] text-faint">支持 JPG / PNG / WebP，记录食材状态、摆放位置或设备环境</span>
                  </button>
                ) : (
                  <div className="grid grid-cols-2 gap-2.5 sm:grid-cols-3">
                    {photos.map((ph) => (
                      <div
                        key={ph.id}
                        className="group relative overflow-hidden rounded-xl border border-line/[0.09] bg-canvas/50"
                      >
                        <button
                          type="button"
                          onClick={() => setLightboxPhoto(ph)}
                          className="block aspect-[4/3] w-full overflow-hidden"
                        >
                          <img
                            src={ph.url}
                            alt={ph.caption || ph.orig_name || '实测照片'}
                            className="h-full w-full object-cover transition-transform duration-300 group-hover:scale-105"
                          />
                        </button>
                        <button
                          type="button"
                          aria-label="删除照片"
                          disabled={deletingPhotoId === ph.id}
                          onClick={() => void removePhoto(ph)}
                          className="absolute right-1.5 top-1.5 flex h-6 w-6 items-center justify-center rounded-full bg-black/60 text-white opacity-0 backdrop-blur transition hover:bg-rose group-hover:opacity-100"
                        >
                          {deletingPhotoId === ph.id ? (
                            <Loader2 size={11} className="animate-spin" />
                          ) : (
                            <Trash2 size={11} />
                          )}
                        </button>
                        <div className="truncate px-2 py-1 text-[10px] text-muted">
                          {ph.caption || ph.orig_name || fmtDateTimeShort(ph.uploaded_at)}
                        </div>
                      </div>
                    ))}
                    <button
                      type="button"
                      onClick={() => setPhotoModalOpen(true)}
                      className="flex aspect-[4/3] flex-col items-center justify-center gap-1.5 rounded-xl border border-dashed border-line/[0.15] bg-line/[0.02] px-2 text-center text-muted transition hover:border-emerald/45 hover:bg-emerald/[0.04] hover:text-emerald"
                    >
                      <ImagePlus size={18} />
                      <span className="text-[11px] font-medium">拖入或点击添加</span>
                    </button>
                  </div>
                )}
              </div>

              {/* 原始 CSV 数据文件卡片（仅保留唯一清晰下载按钮 + 支持直接拖入上传） */}
              <div
                onDragEnter={(e) => {
                  e.preventDefault();
                  e.stopPropagation();
                  csvDragDepthRef.current += 1;
                  setCsvDragOver(true);
                }}
                onDragOver={(e) => {
                  e.preventDefault();
                  e.stopPropagation();
                }}
                onDragLeave={(e) => {
                  e.preventDefault();
                  e.stopPropagation();
                  csvDragDepthRef.current = Math.max(0, csvDragDepthRef.current - 1);
                  if (csvDragDepthRef.current === 0) setCsvDragOver(false);
                }}
                onDrop={(e) => {
                  e.preventDefault();
                  e.stopPropagation();
                  csvDragDepthRef.current = 0;
                  setCsvDragOver(false);
                  if (e.dataTransfer.files?.length) void uploadCsvFiles(e.dataTransfer.files);
                }}
                className={`rounded-xl border p-4 transition ${
                  csvDragOver
                    ? 'border-emerald bg-emerald/[0.06]'
                    : 'border-line/[0.08] bg-line/[0.015]'
                }`}
              >
                <input
                  ref={csvInputRef}
                  type="file"
                  accept=".csv,text/csv"
                  multiple
                  className="hidden"
                  onChange={(e) => {
                    if (e.target.files?.length) void uploadCsvFiles(e.target.files);
                  }}
                />
                <div className="mb-3 flex flex-wrap items-center justify-between gap-2">
                  <div className="flex items-center gap-2 text-[12.5px] font-semibold text-ink">
                    <IconCsvFile size={16} className="text-muted" />
                    <span>原始 CSV 数据</span>
                    <span className="tnum text-[11px] font-normal text-faint">
                      {csvFiles.length > 0 ? `${csvFiles.length} 份 · 支持拖入上传` : '支持拖入上传'}
                    </span>
                  </div>
                  <div className="flex items-center gap-2">
                    {csvFiles.length === 0 && s ? (
                      <a
                        href={`/olfaction/api/samples/${s.id}/csv/download`}
                        download
                        className="btn btn-primary h-7 rounded-lg px-3 text-[11.5px]"
                      >
                        <IconDownloadLine size={13} />
                        下载 CSV
                      </a>
                    ) : null}
                  </div>
                </div>

                {csvFiles.length === 0 ? (
                  <button
                    type="button"
                    disabled={csvUploading || !s}
                    onClick={() => csvInputRef.current?.click()}
                    className={`flex w-full flex-col items-center justify-center gap-1.5 rounded-xl border border-dashed px-4 py-6 text-center transition ${
                      csvDragOver
                        ? 'border-emerald bg-emerald/[0.06] text-emerald'
                        : 'border-line/[0.15] bg-line/[0.02] hover:border-line/[0.3] hover:bg-line/[0.04]'
                    }`}
                  >
                    {csvUploading ? (
                      <Loader2 size={18} className="animate-spin text-muted" />
                    ) : (
                      <Upload size={17} className="text-muted" />
                    )}
                    <span className="text-[11.5px] font-medium text-muted">
                      {csvDragOver ? '松开鼠标即可上传 CSV 文件' : '直接拖入 .csv 文件到此处，或点击选择上传'}
                    </span>
                    <span className="text-[10.5px] text-faint">
                      暂无原始附件 · 点击右上角「下载 CSV」可由数据库帧序列即时导出（UTF-8 BOM）
                    </span>
                  </button>
                ) : (
                  <div className="space-y-2">
                    {csvFiles.map((cf) => (
                      <div
                        key={cf.id}
                        className="flex flex-wrap items-center justify-between gap-2.5 rounded-lg border border-line/[0.08] bg-panel px-3 py-2"
                      >
                        <div className="flex min-w-0 flex-1 items-center gap-2.5">
                          <span className="flex h-8 w-8 shrink-0 items-center justify-center rounded-lg border border-line/[0.09] bg-line/[0.03] text-muted">
                            <IconCsvFile size={17} />
                          </span>
                          <div className="min-w-0">
                            <div className="truncate text-[12px] font-medium text-ink" title={cf.orig_name || cf.filename}>
                              {cf.orig_name || cf.filename}
                            </div>
                            <div className="tnum mt-0.5 flex flex-wrap items-center gap-x-2 text-[10.5px] text-faint">
                              <span>{fmtBytes(cf.size)}</span>
                              {typeof cf.rows === 'number' ? <span>· {cf.rows} 行</span> : null}
                              <span>· {fmtDateTimeShort(cf.uploaded_at)}</span>
                            </div>
                          </div>
                        </div>
                        <div className="flex shrink-0 items-center gap-1.5">
                          <a
                            href={cf.download_url || `/olfaction/api/samples/${s!.id}/csv/download?file_id=${cf.id}`}
                            download
                            className="btn btn-primary h-7 rounded-lg px-2.5 text-[11px]"
                            title="下载此 CSV 文件"
                          >
                            <IconDownloadLine size={12} />
                            下载
                          </a>
                          <button
                            type="button"
                            aria-label="删除 CSV 文件"
                            disabled={deletingCsvId === cf.id}
                            onClick={() => void removeCsvFile(cf)}
                            className="btn h-7 w-7 rounded-lg px-0 text-faint hover:border-rose/35 hover:text-rose"
                            title="删除此 CSV 文件"
                          >
                            {deletingCsvId === cf.id ? (
                              <Loader2 size={11} className="animate-spin" />
                            ) : (
                              <Trash2 size={11} />
                            )}
                          </button>
                        </div>
                      </div>
                    ))}
                    <button
                      type="button"
                      disabled={csvUploading || !s}
                      onClick={() => csvInputRef.current?.click()}
                      className={`flex w-full items-center justify-center gap-1.5 rounded-lg border border-dashed px-3 py-2 text-[11px] font-medium transition ${
                        csvDragOver
                          ? 'border-emerald bg-emerald/[0.06] text-emerald'
                          : 'border-line/[0.14] bg-line/[0.015] text-muted hover:border-line/[0.28] hover:text-ink'
                      }`}
                    >
                      {csvUploading ? <Loader2 size={12} className="animate-spin" /> : <Upload size={12} />}
                      <span>{csvDragOver ? '松开鼠标即可上传 CSV' : '拖入或点击补传更多 CSV 文件'}</span>
                    </button>
                  </div>
                )}
              </div>
            </div>
          ) : null}
        </div>

        {/* 底部固定质检操作栏 */}
        <div className="flex items-center justify-between gap-2 border-t border-line/[0.08] bg-panel px-6 py-3.5">
          <div className="flex items-center gap-1.5 text-[11.5px] text-muted">
            {hasToken ? (
              <>
                <ShieldCheck size={14} className="text-emerald" /> 已授权，可直接审核或删除
              </>
            ) : (
              <>
                <TriangleAlert size={14} className="text-amber" /> 审核或删除需要访问令牌
              </>
            )}
          </div>
          <div className="flex items-center gap-2">
            <button
              type="button"
              className="btn h-8 rounded-lg px-3 text-[12px] text-rose hover:border-rose/35 hover:bg-rose/[0.06]"
              onClick={() => void remove()}
              disabled={busy !== null}
            >
              {busy === 'delete' ? <Loader2 size={13} className="animate-spin" /> : <Trash2 size={13} />}
              删除
            </button>
            {s?.qc_status !== 'rejected' ? (
              <button
                type="button"
                className="btn h-8 rounded-lg px-3 text-[12px]"
                onClick={() => void patchQc('rejected')}
                disabled={busy !== null || !s}
              >
                {busy === 'rejected' ? <Loader2 size={13} className="animate-spin" /> : <X size={13} />}
                剔除
              </button>
            ) : null}
            {s?.qc_status !== 'verified' ? (
              <button
                type="button"
                className="btn btn-primary h-8 rounded-lg px-3.5 text-[12px]"
                onClick={() => void patchQc('verified')}
                disabled={busy !== null || !s}
              >
                {busy === 'verified' ? <Loader2 size={13} className="animate-spin" /> : <Check size={13} />}
                通过审核
                <ChevronRight size={13} />
              </button>
            ) : null}
          </div>
        </div>
      </aside>

      {photoModalOpen ? (
        <div
          className="fixed inset-0 z-[105] flex items-center justify-center p-4"
          onClick={closePhotoModal}
        >
          <div className="absolute inset-0 bg-black/55 backdrop-blur-[4px]" />
          <div
            className="card relative z-10 flex max-h-[86vh] w-full max-w-[560px] flex-col overflow-hidden p-5 shadow-[0_24px_80px_-16px_rgba(0,0,0,0.5)]"
            onClick={(e) => e.stopPropagation()}
          >
            <div className="flex items-start justify-between gap-3">
              <div>
                <h3 className="text-[14.5px] font-semibold text-ink">上传实测照片</h3>
                <p className="mt-0.5 text-[11px] text-muted">
                  直接拖入图片、按 Ctrl+V 粘贴截图，或点击下方区域选择本地照片
                </p>
              </div>
              <button
                type="button"
                onClick={closePhotoModal}
                disabled={photoUploading}
                className="btn h-7 w-7 shrink-0 px-0"
                aria-label="关闭"
              >
                <X size={14} />
              </button>
            </div>

            <div
              onClick={() => fileInputRef.current?.click()}
              onDragEnter={(e) => {
                e.preventDefault();
                modalDragDepthRef.current += 1;
                setModalDragOver(true);
              }}
              onDragOver={(e) => {
                e.preventDefault();
                e.dataTransfer.dropEffect = 'copy';
              }}
              onDragLeave={(e) => {
                e.preventDefault();
                modalDragDepthRef.current = Math.max(0, modalDragDepthRef.current - 1);
                if (modalDragDepthRef.current === 0) setModalDragOver(false);
              }}
              onDrop={(e) => {
                e.preventDefault();
                modalDragDepthRef.current = 0;
                setModalDragOver(false);
                stagePhotoFiles(e.dataTransfer.files);
              }}
              className={`mt-3.5 flex cursor-pointer flex-col items-center justify-center gap-1.5 rounded-2xl border-2 border-dashed px-5 py-8 text-center transition ${
                modalDragOver
                  ? 'border-emerald bg-emerald/[0.08] text-emerald'
                  : 'border-line/[0.18] bg-line/[0.02] hover:border-emerald/45 hover:bg-emerald/[0.03]'
              }`}
            >
              <span className="flex h-10 w-10 items-center justify-center rounded-xl border border-emerald/25 bg-emerald/10 text-emerald">
                <Upload size={18} />
              </span>
              <span className="text-[12.5px] font-semibold text-ink">
                {modalDragOver ? '松开鼠标即可添加到待传列表' : '将照片拖到这里，或点击选择文件'}
              </span>
              <span className="text-[11px] text-faint">
                支持 JPG / PNG / WebP / GIF · 也支持 Ctrl + V 直接粘贴截图或微信图片
              </span>
            </div>

            {stagedPhotos.length > 0 ? (
              <div className="mt-3.5 flex-1 space-y-2 overflow-y-auto pr-1">
                <div className="flex items-center justify-between text-[11px] text-muted">
                  <span className="tnum font-medium">待上传 {stagedPhotos.length} 张</span>
                  <button
                    type="button"
                    disabled={photoUploading}
                    onClick={clearStagedPhotos}
                    className="text-[11px] text-faint transition hover:text-rose"
                  >
                    清空列表
                  </button>
                </div>
                <div className="grid grid-cols-2 gap-2.5 sm:grid-cols-3">
                  {stagedPhotos.map((item) => (
                    <div
                      key={item.id}
                      className="group relative overflow-hidden rounded-xl border border-line/[0.1] bg-canvas/50 p-1.5"
                    >
                      <div className="relative aspect-[4/3] overflow-hidden rounded-lg">
                        <img
                          src={item.previewUrl}
                          alt={item.file.name}
                          className="h-full w-full object-cover"
                        />
                        <button
                          type="button"
                          disabled={photoUploading}
                          onClick={() => {
                            URL.revokeObjectURL(item.previewUrl);
                            setStagedPhotos((prev) => prev.filter((p) => p.id !== item.id));
                          }}
                          className="absolute right-1 top-1 flex h-5 w-5 items-center justify-center rounded-full bg-black/65 text-white transition hover:bg-rose"
                          aria-label="移除照片"
                        >
                          <X size={11} />
                        </button>
                      </div>
                      <input
                        type="text"
                        maxLength={80}
                        placeholder="添加说明（可选）"
                        value={item.caption}
                        onChange={(e) => {
                          const val = e.target.value;
                          setStagedPhotos((prev) =>
                            prev.map((p) => (p.id === item.id ? { ...p, caption: val } : p)),
                          );
                        }}
                        className="mt-1.5 w-full rounded-md border border-line/[0.1] bg-panel px-2 py-1 text-[10.5px] text-ink outline-none focus:border-emerald/50"
                      />
                    </div>
                  ))}
                </div>
              </div>
            ) : null}

            <div className="mt-4 flex items-center justify-end gap-2 border-t border-line/[0.07] pt-3">
              <button
                type="button"
                disabled={photoUploading}
                onClick={closePhotoModal}
                className="btn h-8 px-3 text-[12px]"
              >
                取消
              </button>
              <button
                type="button"
                disabled={photoUploading || stagedPhotos.length === 0}
                onClick={() => void uploadStagedPhotos()}
                className="btn btn-primary h-8 px-4 text-[12px]"
              >
                {photoUploading ? <Loader2 size={13} className="animate-spin" /> : <Upload size={13} />}
                {photoUploading
                  ? '上传中…'
                  : stagedPhotos.length > 0
                    ? `开始上传（${stagedPhotos.length}）`
                    : '开始上传'}
              </button>
            </div>
          </div>
        </div>
      ) : null}

      {lightboxPhoto ? (
        <div
          className="fixed inset-0 z-[110] flex items-center justify-center bg-black/85 p-6 backdrop-blur-sm"
          onClick={() => setLightboxPhoto(null)}
        >
          <button
            type="button"
            onClick={() => setLightboxPhoto(null)}
            className="absolute right-5 top-5 flex h-9 w-9 items-center justify-center rounded-full bg-white/10 text-white transition hover:bg-white/20"
            aria-label="关闭大图"
          >
            <X size={18} />
          </button>
          <div className="max-h-[90vh] max-w-[92vw]" onClick={(e) => e.stopPropagation()}>
            <img
              src={lightboxPhoto.url}
              alt={lightboxPhoto.caption || lightboxPhoto.orig_name || '实测照片'}
              className="max-h-[82vh] max-w-full rounded-xl object-contain shadow-2xl"
            />
            <div className="mt-2.5 flex items-center justify-between gap-4 text-[12px] text-white/80">
              <span>{lightboxPhoto.caption || lightboxPhoto.orig_name || '实测照片'}</span>
              <span className="tnum text-white/60">{fmtTime(lightboxPhoto.uploaded_at)}</span>
            </div>
          </div>
        </div>
      ) : null}
    </div>
  );

  return createPortal(drawerContent, document.body);
}
