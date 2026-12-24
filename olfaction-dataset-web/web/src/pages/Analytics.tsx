import { useCallback, useEffect, useMemo, useState } from 'react';
import type { ReactNode } from 'react';
import { useNavigate } from 'react-router-dom';
import type { EChartsOption } from 'echarts';
import {
  Activity, BarChart3, CheckCircle2, Clock3, Compass, Cpu, FlaskConical,
  Layers, Loader2, PieChart, RefreshCw, ShieldCheck, SlidersHorizontal, Sparkles, XCircle,
} from 'lucide-react';
import { EChart } from '../components/EChart';
import { Badge, Empty, ErrorNote, Panel, SectionHead } from '../components/ui';
import { apiGet } from '../lib/api';
import { peekAnalytics, prefetchAnalytics, rememberAnalytics } from '../lib/analyticsPrefetch';
import { baseAxisStyle, baseTooltipStyle, usePalette } from '../lib/palette';
import {
  CATEGORY_LABEL, ENV_LABEL, FRESHNESS_LABEL, SPLIT_LABEL, fmtInt, fmtNum,
} from '../lib/format';
import type { Analytics as AnalyticsData, EnvDomain, FoodCategory, Freshness } from '../lib/types';

const LEVELS: Freshness[] = ['fresh', 'sub_fresh', 'spoiled', 'na'];

function ChartPanel({
  title, hint, icon, iconTone, children, right, height = 250,
}: {
  title: string;
  hint?: string;
  icon: ReactNode;
  iconTone: string;
  children: ReactNode;
  right?: ReactNode;
  height?: number;
}) {
  return (
    <Panel padded={false} className="overflow-hidden transition-colors duration-200 hover:border-line/[0.14]">
      <div className="flex items-center justify-between gap-3 border-b border-line/[0.07] px-4 py-3">
        <div className="flex min-w-0 items-center gap-2.5">
          <span className={`flex h-7 w-7 shrink-0 items-center justify-center rounded-lg border ${iconTone}`}>
            {icon}
          </span>
          <div className="min-w-0">
            <div className="truncate text-[13px] font-semibold tracking-[-0.01em] text-ink">{title}</div>
            {hint ? <div className="mt-0.5 truncate text-[10.5px] leading-4 text-faint">{hint}</div> : null}
          </div>
        </div>
        {right ? <div className="shrink-0">{right}</div> : null}
      </div>
      <div className="px-1.5 py-1" style={{ minHeight: height }}>{children}</div>
    </Panel>
  );
}

export function Analytics() {
  const navigate = useNavigate();
  const p = usePalette();
  const initialData = useMemo(() => peekAnalytics(true), []);
  const [data, setData] = useState<AnalyticsData | null>(initialData);
  const [loading, setLoading] = useState(!initialData);
  const [refreshing, setRefreshing] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [excludeBlank, setExcludeBlank] = useState(false);
  const [onlyVerified, setOnlyVerified] = useState(false);
  const [scatterMode, setScatterMode] = useState<'co2_ratio' | 'ah_rs' | 'temp_rs'>('co2_ratio');
  const [boxMetric, setBoxMetric] = useState<'ratio' | 'rs'>('ratio');

  const isDefaultFilter = !excludeBlank && !onlyVerified;

  const load = useCallback(async (silent = false) => {
    if (silent) setRefreshing(true);
    else setLoading(true);
    setError(null);
    try {
      const next = await apiGet<AnalyticsData>('/analytics', {
        scatterLimit: 800,
        excludeBlank: excludeBlank ? 1 : undefined,
        qc_status: onlyVerified ? 'verified' : undefined,
      });
      if (!excludeBlank && !onlyVerified) rememberAnalytics(next);
      setData(next);
    } catch (err) {
      if (!silent) setError((err as Error).message);
    } finally {
      setLoading(false);
      setRefreshing(false);
    }
  }, [excludeBlank, onlyVerified]);

  useEffect(() => {
    if (isDefaultFilter) {
      const fresh = peekAnalytics(false);
      if (fresh) {
        setData(fresh);
        setLoading(false);
        return;
      }
      const stale = peekAnalytics(true);
      if (stale) {
        setData(stale);
        setLoading(false);
        void load(true);
        return;
      }
      let alive = true;
      setLoading(true);
      void prefetchAnalytics().then((res) => {
        if (!alive) return;
        if (res) {
          setData(res);
          setLoading(false);
        } else {
          void load(false);
        }
      });
      return () => {
        alive = false;
      };
    }
    void load(Boolean(data));
    return undefined;
  }, [load, isDefaultFilter]);

  const axis = useMemo(() => baseAxisStyle(p), [p]);
  const tooltip = useMemo(() => baseTooltipStyle(p), [p]);
  const hasSamples = (data?.categories.reduce((a, c) => a + c.samples, 0) ?? 0) > 0;

  /* 1. 类别均衡 */
  const categoryOption = useMemo<EChartsOption>(() => {
    const cats = (data?.categories ?? []).filter((c) => c.batches > 0 || c.samples > 0);
    const list = cats.length ? cats : (data?.categories ?? []);
    return {
      animationDuration: 320,
      animationEasing: 'cubicOut',
      grid: { left: 42, right: 18, top: 34, bottom: 28 },
      tooltip: {
        ...tooltip,
        trigger: 'axis',
        axisPointer: {
          type: 'shadow',
          shadowStyle: { color: p.isDark ? 'rgba(255,255,255,0.03)' : 'rgba(15,23,42,0.03)' },
        },
      },
      legend: {
        right: 8,
        top: 4,
        icon: 'roundRect',
        itemWidth: 10,
        itemHeight: 6,
        itemGap: 14,
        textStyle: { color: p.muted, fontSize: 11 },
      },
      xAxis: {
        type: 'category',
        data: list.map((c) => CATEGORY_LABEL[c.category as FoodCategory]),
        ...axis,
        splitLine: { show: false },
      },
      yAxis: {
        type: 'value',
        minInterval: 1,
        splitNumber: 3,
        ...axis,
        axisLine: { show: false },
      },
      series: [
        {
          name: '批次',
          type: 'bar',
          barMaxWidth: 26,
          barGap: '28%',
          itemStyle: {
            color: {
              type: 'linear',
              x: 0, y: 0, x2: 0, y2: 1,
              colorStops: [
                { offset: 0, color: p.emerald },
                { offset: 1, color: p.isDark ? 'rgba(16, 185, 129, 0.52)' : 'rgba(5, 150, 105, 0.62)' },
              ],
            },
            borderRadius: [6, 6, 0, 0],
          },
          label: { show: true, position: 'top', color: p.muted, fontSize: 10.5, distance: 5 },
          data: list.map((c) => c.batches),
        },
        {
          name: '样本',
          type: 'bar',
          barMaxWidth: 26,
          itemStyle: {
            color: {
              type: 'linear',
              x: 0, y: 0, x2: 0, y2: 1,
              colorStops: [
                { offset: 0, color: p.cyan },
                { offset: 1, color: p.isDark ? 'rgba(6, 182, 212, 0.52)' : 'rgba(8, 145, 178, 0.62)' },
              ],
            },
            borderRadius: [6, 6, 0, 0],
          },
          label: { show: true, position: 'top', color: p.muted, fontSize: 10.5, distance: 5 },
          data: list.map((c) => c.samples),
        },
      ],
    };
  }, [data, p, axis, tooltip]);

  /* 2. 新鲜度分布（堆叠到大类） */
  const freshnessOption = useMemo<EChartsOption>(() => {
    const rows = (data?.matrix ?? []).filter((m) => Object.values(m.counts).some((v) => v > 0));
    return {
      animationDuration: 320,
      animationEasing: 'cubicOut',
      grid: { left: 42, right: 18, top: 34, bottom: 28 },
      tooltip: {
        ...tooltip,
        trigger: 'axis',
        axisPointer: {
          type: 'shadow',
          shadowStyle: { color: p.isDark ? 'rgba(255,255,255,0.03)' : 'rgba(15,23,42,0.03)' },
        },
      },
      legend: {
        right: 8,
        top: 4,
        icon: 'roundRect',
        itemWidth: 10,
        itemHeight: 6,
        itemGap: 12,
        textStyle: { color: p.muted, fontSize: 11 },
      },
      xAxis: {
        type: 'category',
        data: rows.map((m) => CATEGORY_LABEL[m.category as FoodCategory]),
        ...axis,
        splitLine: { show: false },
      },
      yAxis: {
        type: 'value',
        minInterval: 1,
        splitNumber: 3,
        ...axis,
        axisLine: { show: false },
      },
      series: LEVELS.map((lv) => ({
        name: FRESHNESS_LABEL[lv],
        type: 'bar' as const,
        stack: 'all',
        barMaxWidth: 32,
        itemStyle: {
          color: p.level[lv],
          borderRadius: [5, 5, 0, 0],
        },
        data: rows.map((m) => m.counts[lv] ?? 0),
      })),
    };
  }, [data, p, axis, tooltip]);

  const shownCategoryKeys = useMemo(() => {
    const cats = (data?.categories ?? []).filter((c) => c.batches > 0 || c.samples > 0);
    return (cats.length ? cats : (data?.categories ?? [])).map((c) => c.category as FoodCategory);
  }, [data]);

  const categoryChartEvents = useMemo(
    () => ({
      click: (params: unknown) => {
        const idx = (params as { dataIndex?: number })?.dataIndex;
        if (typeof idx === 'number' && shownCategoryKeys[idx]) {
          navigate(`/dataset?category=${shownCategoryKeys[idx]}`);
        }
      },
    }),
    [shownCategoryKeys, navigate],
  );

  const scatterChartEvents = useMemo(
    () => ({
      click: (params: unknown) => {
        const id = (params as { data?: { raw?: { id?: number } } })?.data?.raw?.id;
        if (typeof id === 'number' && id > 0) {
          navigate(`/dataset?sample=${id}`);
        }
      },
    }),
    [navigate],
  );

  /* 3. 多维特征散点图（支持 CO₂ vs Rs/R0 · 绝对湿度 vs Rs · 温度 vs Rs，点击下钻到样本） */
  const scatterOption = useMemo<EChartsOption>(() => {
    const allPts = data?.scatter ?? [];
    const pickXY = (s: AnalyticsData['scatter'][number]): [number, number] | null => {
      if (scatterMode === 'co2_ratio') {
        const x = s.co2_max ?? s.co2;
        const y = s.ratio_min;
        return x !== null && x !== undefined && y !== null && y !== undefined ? [x, y] : null;
      }
      if (scatterMode === 'ah_rs') {
        return s.ah !== null && s.gas !== null ? [s.ah, s.gas] : null;
      }
      return s.temp !== null && s.gas !== null ? [s.temp, s.gas] : null;
    };
    const pts = allPts
      .map((s) => ({ s, xy: pickXY(s) }))
      .filter((item): item is { s: AnalyticsData['scatter'][number]; xy: [number, number] } => item.xy !== null);

    const xName =
      scatterMode === 'co2_ratio' ? 'CO₂ 峰值 ppm' : scatterMode === 'ah_rs' ? '绝对湿度 g/m³' : '温度 °C';
    const yName = scatterMode === 'co2_ratio' ? '最小 Rs/R0' : 'Rs 均值 kΩ';
    const useCategoryColor = scatterMode === 'co2_ratio';

    const groups = useCategoryColor
      ? (['fruit', 'meat', 'vegetable', 'blank', 'mixed'] as FoodCategory[])
          .filter((cat) => pts.some((it) => it.s.category === cat))
          .map((cat) => ({
            name: CATEGORY_LABEL[cat],
            color:
              cat === 'fruit' ? p.amber
                : cat === 'meat' ? p.rose
                  : cat === 'vegetable' ? p.emerald
                    : cat === 'blank' ? p.cyan
                      : p.violet,
            items: pts.filter((it) => it.s.category === cat),
          }))
      : (['fridge_4c', 'room_25c'] as EnvDomain[])
          .filter((d) => pts.some((it) => it.s.domain === d))
          .map((d) => ({
            name: ENV_LABEL[d],
            color: p.domain[d],
            items: pts.filter((it) => it.s.domain === d),
          }));

    return {
      animationDuration: 320,
      animationEasing: 'cubicOut',
      grid: { left: 52, right: 20, top: 32, bottom: 38 },
      tooltip: {
        ...tooltip,
        trigger: 'item',
        formatter: (params: unknown) => {
          const d = params as { data: { value: [number, number]; raw: AnalyticsData['scatter'][number] } };
          const s = d.data.raw;
          const title = s.sub_name ? `${s.sub_name} · #${s.id}` : s.sample_code;
          return [
            `<div style="font-weight:600;margin-bottom:4px;">${title}</div>`,
            `<div style="font-variant-numeric:tabular-nums;">Rs/R0 <b>${s.ratio_min !== null && s.ratio_min !== undefined ? `${fmtNum(s.ratio_min, 2)}×` : '--'}</b> · CO₂ <b>${fmtNum(s.co2_max ?? s.co2, 0)} ppm</b></div>`,
            `<div style="font-variant-numeric:tabular-nums;color:${p.muted};font-size:11px;margin-top:2px;">Rs ${fmtNum(s.gas, 1)} kΩ · 温度 ${fmtNum(s.temp, 1)}°C · 绝湿 ${fmtNum(s.ah, 1)} g/m³</div>`,
            `<div style="color:${p.emerald};font-size:10.5px;margin-top:4px;">点击查看波形详情 →</div>`,
          ].join('');
        },
      },
      legend: {
        right: 8,
        top: 4,
        icon: 'circle',
        itemWidth: 8,
        itemHeight: 8,
        itemGap: 12,
        textStyle: { color: p.muted, fontSize: 11 },
      },
      xAxis: {
        type: 'value',
        name: xName,
        nameLocation: 'middle',
        nameGap: 24,
        nameTextStyle: { color: p.faint, fontSize: 10.5 },
        scale: true,
        splitNumber: 4,
        ...axis,
      },
      yAxis: {
        type: 'value',
        name: yName,
        nameGap: 12,
        nameTextStyle: { color: p.faint, fontSize: 10.5 },
        scale: true,
        splitNumber: 4,
        ...axis,
        axisLine: { show: false },
      },
      series: groups.map((g) => ({
        name: g.name,
        type: 'scatter' as const,
        symbolSize: 11,
        cursor: 'pointer',
        itemStyle: {
          color: g.color,
          opacity: 0.92,
          borderColor: p.panel,
          borderWidth: 2,
          shadowBlur: 8,
          shadowColor: p.isDark ? 'rgba(0,0,0,0.45)' : 'rgba(15,23,42,0.14)',
        },
        emphasis: { scale: 1.4 },
        data: g.items.map((it) => ({ value: it.xy, raw: it.s })),
      })),
    };
  }, [data, p, axis, tooltip, scatterMode]);

  /* 4. Rs/R0（默认抗漂移）或绝对 Rs 与 CO2 箱线分布 */
  const boxOption = useMemo<EChartsOption>(() => {
    const build = (byLevel?: AnalyticsData['rsByLevel']) =>
      LEVELS.map((lv) => {
        const b = byLevel?.[lv];
        if (!b) return null;
        return [b.min, b.q1, b.median, b.q3, b.max];
      });
    const useRatio = boxMetric === 'ratio' && Boolean(data?.ratioByLevel);
    const topSeriesData = build(useRatio ? data?.ratioByLevel : data?.rsByLevel);
    const co2 = build(data?.co2ByLevel);
    return {
      animationDuration: 320,
      animationEasing: 'cubicOut',
      grid: [
        { left: 52, right: 20, top: 26, height: '32%' },
        { left: 52, right: 20, top: '64%', height: '25%' },
      ],
      tooltip: { trigger: 'item', ...tooltip },
      xAxis: [
        {
          type: 'category', gridIndex: 0, data: LEVELS.map((l) => FRESHNESS_LABEL[l]),
          ...axis, splitLine: { show: false }, axisLabel: { show: false },
        },
        {
          type: 'category', gridIndex: 1, data: LEVELS.map((l) => FRESHNESS_LABEL[l]),
          ...axis, splitLine: { show: false },
        },
      ],
      yAxis: [
        {
          type: 'value', gridIndex: 0, name: useRatio ? '最小 Rs/R0' : 'Rs kΩ', scale: true, splitNumber: 3,
          nameTextStyle: { color: p.emerald, fontSize: 10.5, fontWeight: 500 },
          ...axis, axisLine: { show: false },
        },
        {
          type: 'value', gridIndex: 1, name: 'CO₂ ppm', scale: true, splitNumber: 3,
          nameTextStyle: { color: p.cyan, fontSize: 10.5, fontWeight: 500 },
          ...axis, axisLine: { show: false },
        },
      ],
      series: [
        {
          name: useRatio ? '最小 Rs/R0' : 'Rs kΩ',
          type: 'boxplot',
          xAxisIndex: 0,
          yAxisIndex: 0,
          data: topSeriesData.map((v, i) =>
            v ? { value: v, itemStyle: { color: p.level[LEVELS[i]], borderColor: p.level[LEVELS[i]] } } : { value: [] },
          ),
          boxWidth: [12, 28],
          itemStyle: { borderWidth: 1.5 },
        },
        {
          name: 'CO₂',
          type: 'boxplot',
          xAxisIndex: 1,
          yAxisIndex: 1,
          data: co2.map((v, i) =>
            v ? { value: v, itemStyle: { color: p.level[LEVELS[i]], borderColor: p.level[LEVELS[i]] } } : { value: [] },
          ),
          boxWidth: [12, 28],
          itemStyle: { borderWidth: 1.5 },
        },
      ],
    };
  }, [data, p, axis, tooltip, boxMetric]);

  /* 5. split 环图 */
  const splitOption = useMemo<EChartsOption>(() => {
    const entries = (Object.keys(SPLIT_LABEL) as (keyof typeof SPLIT_LABEL)[]).map((k) => ({
      name: SPLIT_LABEL[k],
      value: data?.split[k] ?? 0,
      key: k,
    }));
    const shown = entries.filter((e) => e.value > 0);
    const list = shown.length ? shown : entries;
    const totalBatches = shown.reduce((acc, e) => acc + e.value, 0);
    const colorMap: Record<string, string> = {
      train: p.cyan,
      val: p.violet,
      test: p.amber,
      unassigned: p.isDark ? '#64748B' : '#94A3B8',
    };
    return {
      animationDuration: 320,
      animationEasing: 'cubicOut',
      tooltip: { trigger: 'item', ...tooltip, formatter: '{b}：{c} 个批次（{d}%）' },
      legend: {
        bottom: 6,
        left: 'center',
        icon: 'circle',
        itemWidth: 8,
        itemHeight: 8,
        itemGap: 14,
        textStyle: { color: p.muted, fontSize: 11 },
      },
      series: [
        {
          type: 'pie',
          radius: ['54%', '76%'],
          center: ['50%', '44%'],
          avoidLabelOverlap: true,
          padAngle: shown.length > 1 ? 3 : 0,
          itemStyle: { borderRadius: 6, borderColor: p.panel, borderWidth: 2 },
          label: {
            show: totalBatches > 0,
            position: 'center',
            formatter: () => `{val|${totalBatches}}\n{cap|物理批次}`,
            rich: {
              val: { fontSize: 22, fontWeight: 600, color: p.ink, lineHeight: 26 },
              cap: { fontSize: 10.5, color: p.faint, lineHeight: 16 },
            },
          },
          data: list.map((e) => ({
            name: e.name,
            value: e.value,
            itemStyle: { color: colorMap[e.key] },
          })),
        },
      ],
    };
  }, [data, p, tooltip]);

  const totals = useMemo(() => {
    if (!data) return null;
    const samples = data.categories.reduce((a, c) => a + c.samples, 0);
    const batches = data.categories.reduce((a, c) => a + c.batches, 0);
    const qcTotal = (data.qc.pending ?? 0) + (data.qc.verified ?? 0) + (data.qc.rejected ?? 0);
    const domainSamples = Math.max(1, data.domain.reduce((a, d) => a + d.samples, 0));
    const hasRatio = data.domain.some((d) => d.ratio_mean !== null);
    return {
      samples,
      batches,
      verifyRate: qcTotal ? (data.qc.verified ?? 0) / qcTotal : null,
      ratioMean: data.domain.length && hasRatio
        ? data.domain.reduce((a, d) => a + (d.ratio_mean ?? 0) * d.samples, 0) / domainSamples
        : null,
      gasMean: data.domain.length
        ? data.domain.reduce((a, d) => a + (d.gas_mean ?? 0) * d.samples, 0) / domainSamples
        : null,
    };
  }, [data]);

  const kpiCards = [
    {
      k: excludeBlank ? '食物样本数' : '样本总数',
      v: fmtInt(totals?.samples ?? 0),
      hint: excludeBlank ? '已排除空白对照' : 'ds_samples 真实入库',
      icon: <FlaskConical size={16} />,
      tone: 'border-emerald/25 bg-emerald/10 text-emerald',
    },
    {
      k: '物理批次',
      v: fmtInt(totals?.batches ?? 0),
      hint: 'ds_batches 独立防泄露',
      icon: <Layers size={16} />,
      tone: 'border-cyan/25 bg-cyan/10 text-cyan',
    },
    {
      k: '核验通过率',
      v: totals?.verifyRate === null || totals?.verifyRate === undefined ? '--' : `${(totals.verifyRate * 100).toFixed(1)}%`,
      hint: '已通过 / 全部样本',
      icon: <ShieldCheck size={16} />,
      tone: 'border-violet/25 bg-violet/10 text-violet',
    },
    {
      k: 'Rs/R0 响应均值',
      v: totals?.ratioMean === null || totals?.ratioMean === undefined ? '--' : `${fmtNum(totals.ratioMean, 2)}×`,
      hint: totals?.gasMean != null ? `Rs 均值 ${fmtNum(totals.gasMean, 1)} kΩ` : '归一化抗环境漂移',
      icon: <Activity size={16} />,
      tone: 'border-amber/25 bg-amber/10 text-amber',
    },
  ];

  return (
    <div className="mx-auto max-w-[1160px] px-5 pb-14 pt-8 sm:px-6">
      <SectionHead
        eyebrow="Distribution Analysis"
        title="数据分布分析"
        desc="支持排除空白对照、切换 Rs/R0 抗漂移比值与多维特征散点；点击柱状图或散点可直接下钻到数据集详情。"
        right={
          <div className="flex flex-wrap items-center gap-2">
            <div className="inline-flex rounded-xl border border-line/[0.1] bg-line/[0.03] p-0.5">
              <button
                type="button"
                onClick={() => setExcludeBlank(false)}
                className={`h-7 rounded-lg px-2.5 text-[11.5px] font-medium transition ${
                  !excludeBlank ? 'bg-panel text-ink shadow-sm' : 'text-muted hover:text-ink'
                }`}
              >
                全部样本
              </button>
              <button
                type="button"
                onClick={() => setExcludeBlank(true)}
                className={`h-7 rounded-lg px-2.5 text-[11.5px] font-medium transition ${
                  excludeBlank ? 'bg-panel text-emerald shadow-sm' : 'text-muted hover:text-ink'
                }`}
              >
                仅食物
              </button>
            </div>
            <button
              type="button"
              onClick={() => setOnlyVerified((v) => !v)}
              className={`inline-flex h-8 items-center gap-1.5 rounded-xl border px-3 text-[11.5px] font-medium transition ${
                onlyVerified
                  ? 'border-emerald/40 bg-emerald/[0.12] text-emerald'
                  : 'border-line/[0.1] bg-line/[0.03] text-muted hover:text-ink'
              }`}
            >
              <ShieldCheck size={12} /> 仅已核验
            </button>
            <button
              type="button"
              className="btn h-8 rounded-xl px-3 text-[11.5px]"
              onClick={() => void load(Boolean(data))}
            >
              {loading || refreshing ? <Loader2 size={13} className="animate-spin text-emerald" /> : <RefreshCw size={13} />}
              刷新
            </button>
          </div>
        }
      />

      {error ? (
        <div className="mt-4">
          <ErrorNote message={error} onRetry={() => void load()} />
        </div>
      ) : null}

      {/* 4 个带彩色图标徽章的 KPI 卡片 */}
      <div className="mt-6 grid gap-3.5 sm:grid-cols-2 lg:grid-cols-4">
        {kpiCards.map((s) => (
          <Panel
            key={s.k}
            className="flex items-start justify-between gap-3 py-4 transition-colors duration-200 hover:border-line/[0.15]"
          >
            <div className="min-w-0">
              <div className="text-[12px] font-medium text-muted">{s.k}</div>
              <div className="tnum mt-1.5 text-[24px] font-semibold leading-7 tracking-[-0.02em] text-ink">
                {s.v}
              </div>
              <div className="mt-1 text-[10.5px] text-faint">{s.hint}</div>
            </div>
            <span className={`flex h-9 w-9 shrink-0 items-center justify-center rounded-xl border ${s.tone}`}>
              {s.icon}
            </span>
          </Panel>
        ))}
      </div>

      {!hasSamples && !loading ? (
        <div className="mt-4">
          <Panel>
            <Empty
              title="库内暂无标注样本"
              desc="图表需要有真实样本才能成形；通过上位机录制上传首条样本后，此处会自动显示类别分布、域偏移与特征分布。"
            />
          </Panel>
        </div>
      ) : null}

      <div className="mt-4 grid gap-4 lg:grid-cols-2">
        <ChartPanel
          title="类别均衡"
          hint="每个食物大类的物理批次与样本数量 · 点击柱条查看对应大类"
          icon={<BarChart3 size={14} />}
          iconTone="border-emerald/25 bg-emerald/10 text-emerald"
        >
          <EChart option={categoryOption} height={248} onEvents={categoryChartEvents} />
        </ChartPanel>

        <ChartPanel
          title="新鲜度分布"
          hint="按食物大类堆叠新鲜 / 次新鲜 / 腐败 / 未标注"
          icon={<Sparkles size={14} />}
          iconTone="border-amber/25 bg-amber/10 text-amber"
        >
          <EChart option={freshnessOption} height={248} />
        </ChartPanel>

        <ChartPanel
          title="多维特征与环境偏移"
          hint="点击任意样本点可直接打开对应时序波形抽屉"
          icon={<Compass size={14} />}
          iconTone="border-cyan/25 bg-cyan/10 text-cyan"
          right={
            <div className="inline-flex rounded-lg border border-line/[0.1] bg-line/[0.03] p-0.5 text-[10.5px]">
              {(
                [
                  { k: 'co2_ratio', l: 'CO₂·Rs/R0' },
                  { k: 'ah_rs', l: '绝湿·Rs' },
                  { k: 'temp_rs', l: '温度·Rs' },
                ] as const
              ).map((m) => (
                <button
                  key={m.k}
                  type="button"
                  onClick={() => setScatterMode(m.k)}
                  className={`rounded-md px-2 py-0.5 font-medium transition ${
                    scatterMode === m.k ? 'bg-panel text-ink shadow-sm' : 'text-muted hover:text-ink'
                  }`}
                >
                  {m.l}
                </button>
              ))}
            </div>
          }
          height={280}
        >
          <EChart option={scatterOption} height={280} onEvents={scatterChartEvents} />
        </ChartPanel>

        <ChartPanel
          title={boxMetric === 'ratio' ? 'Rs/R0 与 CO₂ 分布' : '绝对 Rs 与 CO₂ 分布'}
          hint={
            boxMetric === 'ratio'
              ? '按新鲜度分组的归一化响应比（跨天抗湿度漂移，越低响应越强）'
              : '按新鲜度分组的绝对 Rs 与 CO₂ 分位数箱线图'
          }
          icon={<SlidersHorizontal size={14} />}
          iconTone="border-violet/25 bg-violet/10 text-violet"
          right={
            <div className="inline-flex rounded-lg border border-line/[0.1] bg-line/[0.03] p-0.5 text-[10.5px]">
              <button
                type="button"
                onClick={() => setBoxMetric('ratio')}
                className={`rounded-md px-2 py-0.5 font-medium transition ${
                  boxMetric === 'ratio' ? 'bg-panel text-ink shadow-sm' : 'text-muted hover:text-ink'
                }`}
              >
                Rs/R0
              </button>
              <button
                type="button"
                onClick={() => setBoxMetric('rs')}
                className={`rounded-md px-2 py-0.5 font-medium transition ${
                  boxMetric === 'rs' ? 'bg-panel text-ink shadow-sm' : 'text-muted hover:text-ink'
                }`}
              >
                绝对 Rs
              </button>
            </div>
          }
          height={300}
        >
          <EChart option={boxOption} height={300} />
        </ChartPanel>

        <ChartPanel
          title="数据集切分占比"
          hint="以物理批次为单位统计，杜绝同批次数据泄露"
          icon={<PieChart size={14} />}
          iconTone="border-cyan/25 bg-cyan/10 text-cyan"
          height={244}
        >
          <EChart option={splitOption} height={244} />
        </ChartPanel>

        <ChartPanel
          title="采集来源与质检"
          hint="上位机来源分布、质检核验状态与环境域样本量"
          icon={<Cpu size={14} />}
          iconTone="border-emerald/25 bg-emerald/10 text-emerald"
          height={244}
        >
          <div className="space-y-4 px-3.5 py-3.5">
            <div>
              <div className="label-xs mb-2">采集终端来源</div>
              {data?.sources.length ? (
                <div className="flex flex-wrap gap-1.5">
                  {data.sources.map((s) => (
                    <Badge key={s.source_client} className="border-line/12 bg-line/[0.04] px-2.5 text-muted">
                      <Cpu size={10} className="text-emerald" />
                      {s.source_client}
                      <span className="tnum ml-1 font-semibold text-ink">{s.n}</span>
                    </Badge>
                  ))}
                </div>
              ) : (
                <div className="text-[11.5px] text-faint">暂无样本</div>
              )}
            </div>

            <div>
              <div className="label-xs mb-2">质检核验状态</div>
              <div className="grid grid-cols-3 gap-2.5">
                {[
                  {
                    k: 'verified' as const,
                    label: '已通过',
                    icon: <CheckCircle2 size={13} className="text-emerald" />,
                    tone: 'border-emerald/20 bg-emerald/[0.06]',
                  },
                  {
                    k: 'pending' as const,
                    label: '待审核',
                    icon: <Clock3 size={13} className="text-amber" />,
                    tone: 'border-amber/20 bg-amber/[0.06]',
                  },
                  {
                    k: 'rejected' as const,
                    label: '已剔除',
                    icon: <XCircle size={13} className="text-rose" />,
                    tone: 'border-rose/20 bg-rose/[0.06]',
                  },
                ].map((st) => (
                  <button
                    key={st.k}
                    type="button"
                    onClick={() => navigate(`/dataset?qc_status=${st.k}`)}
                    className={`rounded-[11px] border px-3 py-2.5 text-left transition hover:brightness-110 ${st.tone}`}
                  >
                    <div className="flex items-center gap-1.5 text-[10.5px] text-muted">
                      {st.icon}
                      {st.label}
                    </div>
                    <div className="tnum mt-1 text-[17px] font-semibold text-ink">
                      {fmtInt(data?.qc[st.k] ?? 0)}
                    </div>
                  </button>
                ))}
              </div>
            </div>

            <div>
              <div className="label-xs mb-2">环境域样本量</div>
              <div className="space-y-2">
                {(data?.domain ?? []).map((d) => (
                  <div key={d.env_domain} className="flex items-center gap-2.5">
                    <span className="w-[64px] shrink-0 text-[11px] font-medium text-muted">
                      {ENV_LABEL[d.env_domain]}
                    </span>
                    <div className="h-2 flex-1 overflow-hidden rounded-full bg-line/[0.07]">
                      <div
                        className="h-full rounded-full transition-[width] duration-500"
                        style={{
                          width: `${Math.min(100, (d.samples / Math.max(1, ...(data?.domain ?? []).map((x) => x.samples))) * 100)}%`,
                          background: p.domain[d.env_domain],
                        }}
                      />
                    </div>
                    <span className="tnum w-8 text-right text-[11px] font-medium text-ink">{d.samples}</span>
                  </div>
                ))}
                {data && data.domain.length === 0 ? <div className="text-[11.5px] text-faint">暂无样本</div> : null}
              </div>
            </div>
          </div>
        </ChartPanel>
      </div>

      {loading && !data ? (
        <div className="mt-4 flex items-center justify-center gap-2 py-10 text-faint">
          <Loader2 size={14} className="animate-spin text-emerald" /> 正在计算分布…
        </div>
      ) : null}
    </div>
  );
}
