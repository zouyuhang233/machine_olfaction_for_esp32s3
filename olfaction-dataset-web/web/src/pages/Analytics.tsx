import { useCallback, useEffect, useMemo, useState } from 'react';
import type { EChartsOption } from 'echarts';
import { BarChart3, Loader2, RefreshCw, ScatterChart, Target } from 'lucide-react';
import { EChart } from '../components/EChart';
import { Badge, Empty, ErrorNote, Panel, SectionHead } from '../components/ui';
import { apiGet } from '../lib/api';
import { baseAxisStyle, baseTooltipStyle, usePalette } from '../lib/palette';
import {
  CATEGORY_LABEL, ENV_LABEL, FRESHNESS_LABEL, SPLIT_LABEL, fmtInt, fmtNum,
} from '../lib/format';
import type { Analytics as AnalyticsData, EnvDomain, FoodCategory, Freshness } from '../lib/types';

const LEVELS: Freshness[] = ['fresh', 'sub_fresh', 'spoiled', 'na'];

function ChartPanel({
  title, hint, children, right, height = 250,
}: {
  title: string;
  hint?: string;
  children: React.ReactNode;
  right?: React.ReactNode;
  height?: number;
}) {
  return (
    <Panel padded={false} className="overflow-hidden">
      <div className="flex items-start justify-between gap-2 border-b border-line/[0.07] px-4 py-2.5">
        <div className="min-w-0">
          <div className="text-[12px] font-medium">{title}</div>
          {hint ? <div className="mt-0.5 text-[10px] leading-4 text-faint">{hint}</div> : null}
        </div>
        {right}
      </div>
      <div style={{ minHeight: height }}>{children}</div>
    </Panel>
  );
}

export function Analytics() {
  const p = usePalette();
  const [data, setData] = useState<AnalyticsData | null>(null);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);

  const load = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      setData(await apiGet<AnalyticsData>('/analytics', { scatterLimit: 800 }));
    } catch (err) {
      setError((err as Error).message);
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  const axis = baseAxisStyle(p);
  const tooltip = baseTooltipStyle(p);
  const hasSamples = (data?.categories.reduce((a, c) => a + c.samples, 0) ?? 0) > 0;

  /* 1. 类别均衡 */
  const categoryOption = useMemo<EChartsOption>(() => {
    const cats = (data?.categories ?? []).filter((c) => c.batches > 0 || c.samples > 0);
    const list = cats.length ? cats : (data?.categories ?? []);
    return {
      animationDuration: 500,
      grid: { left: 44, right: 16, top: 22, bottom: 26 },
      tooltip: { trigger: 'axis', axisPointer: { type: 'shadow' }, ...tooltip },
      legend: {
        right: 4, top: 0, itemWidth: 8, itemHeight: 8, itemGap: 12,
        textStyle: { color: p.muted, fontSize: 10 },
      },
      xAxis: {
        type: 'category',
        data: list.map((c) => CATEGORY_LABEL[c.category as FoodCategory]),
        ...axis,
        splitLine: { show: false },
      },
      yAxis: { type: 'value', minInterval: 1, ...axis, axisLine: { show: false } },
      series: [
        {
          name: '批次',
          type: 'bar',
          barWidth: 14,
          itemStyle: { color: p.emerald, borderRadius: [3, 3, 0, 0] },
          data: list.map((c) => c.batches),
        },
        {
          name: '样本',
          type: 'bar',
          barWidth: 14,
          itemStyle: { color: p.cyan, borderRadius: [3, 3, 0, 0], opacity: 0.85 },
          data: list.map((c) => c.samples),
        },
      ],
    };
  }, [data, p, axis, tooltip]);

  /* 2. 新鲜度分布（堆叠到大类） */
  const freshnessOption = useMemo<EChartsOption>(() => {
    const rows = (data?.matrix ?? []).filter((m) => Object.values(m.counts).some((v) => v > 0));
    return {
      animationDuration: 500,
      grid: { left: 44, right: 16, top: 22, bottom: 26 },
      tooltip: { trigger: 'axis', axisPointer: { type: 'shadow' }, ...tooltip },
      legend: {
        right: 4, top: 0, itemWidth: 8, itemHeight: 8, itemGap: 12,
        textStyle: { color: p.muted, fontSize: 10 },
      },
      xAxis: {
        type: 'category',
        data: rows.map((m) => CATEGORY_LABEL[m.category as FoodCategory]),
        ...axis,
        splitLine: { show: false },
      },
      yAxis: { type: 'value', minInterval: 1, ...axis, axisLine: { show: false } },
      series: LEVELS.map((lv, i) => ({
        name: FRESHNESS_LABEL[lv],
        type: 'bar' as const,
        stack: 'all',
        barWidth: 18,
        itemStyle: {
          color: p.level[lv],
          borderRadius: i === LEVELS.length - 1 ? [3, 3, 0, 0] : [0, 0, 0, 0],
        },
        data: rows.map((m) => m.counts[lv] ?? 0),
      })),
    };
  }, [data, p, axis, tooltip]);

  /* 3. 环境域偏移散点 */
  const scatterOption = useMemo<EChartsOption>(() => {
    const pts = (data?.scatter ?? []).filter((s) => s.temp !== null && s.gas !== null);
    const domains: EnvDomain[] = ['fridge_4c', 'room_25c', 'chamber', 'mixed_odor'];
    return {
      animationDuration: 500,
      grid: { left: 52, right: 18, top: 26, bottom: 34 },
      tooltip: {
        ...tooltip,
        trigger: 'item',
        formatter: (params: unknown) => {
          const d = params as { data: { value: [number, number]; raw: (typeof pts)[number] } };
          const s = d.data.raw;
          return [
            `<div style="font-weight:600">${s.sample_code}</div>`,
            `温度 ${fmtNum(s.temp, 2)} °C · Rs ${fmtNum(s.gas, 2)} kΩ`,
            `${ENV_LABEL[s.domain as EnvDomain] ?? '--'} · ${CATEGORY_LABEL[s.category]} · ${FRESHNESS_LABEL[s.level]}`,
          ].join('<br/>');
        },
      },
      legend: {
        right: 4, top: 0, itemWidth: 8, itemHeight: 8, itemGap: 12,
        textStyle: { color: p.muted, fontSize: 10 },
      },
      xAxis: {
        type: 'value',
        name: '温度 °C',
        nameLocation: 'middle',
        nameGap: 26,
        nameTextStyle: { color: p.faint, fontSize: 9.5 },
        ...axis,
      },
      yAxis: {
        type: 'value',
        name: 'Rs kΩ',
        nameGap: 12,
        nameTextStyle: { color: p.faint, fontSize: 9.5 },
        scale: true,
        ...axis,
        axisLine: { show: false },
      },
      series: domains
        .filter((d) => pts.some((s) => s.domain === d))
        .map((d) => ({
          name: ENV_LABEL[d],
          type: 'scatter' as const,
          symbolSize: 7,
          itemStyle: { color: p.domain[d], opacity: 0.85, borderColor: p.panel, borderWidth: 1 },
          emphasis: { itemStyle: { opacity: 1, borderWidth: 1.5 } },
          data: pts
            .filter((s) => s.domain === d)
            .map((s) => ({ value: [s.temp as number, s.gas as number], raw: s })),
        })),
    };
  }, [data, p, axis, tooltip]);

  /* 4. Rs / CO2 箱线分布 */
  const boxOption = useMemo<EChartsOption>(() => {
    const build = (byLevel: AnalyticsData['rsByLevel']) =>
      LEVELS.map((lv) => {
        const b = byLevel[lv];
        if (!b) return null;
        return [b.min, b.q1, b.median, b.q3, b.max];
      });
    const rs = build(data?.rsByLevel ?? ({} as AnalyticsData['rsByLevel']));
    const co2 = build(data?.co2ByLevel ?? ({} as AnalyticsData['rsByLevel']));
    return {
      animationDuration: 500,
      grid: [
        { left: 52, right: 18, top: 24, height: '32%' },
        { left: 52, right: 18, top: '62%', height: '26%' },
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
          type: 'value', gridIndex: 0, name: 'Rs kΩ', scale: true,
          nameTextStyle: { color: p.emerald, fontSize: 9.5 },
          ...axis, axisLine: { show: false },
        },
        {
          type: 'value', gridIndex: 1, name: 'CO₂ ppm', scale: true,
          nameTextStyle: { color: p.cyan, fontSize: 9.5 },
          ...axis, axisLine: { show: false },
        },
      ],
      series: [
        {
          name: 'Rs',
          type: 'boxplot',
          xAxisIndex: 0,
          yAxisIndex: 0,
          data: rs.map((v, i) => (v ? { value: v, itemStyle: { color: p.level[LEVELS[i]] } } : null)).filter((x): x is { value: number[]; itemStyle: { color: string } } => x !== null),
          boxWidth: [10, 26],
          itemStyle: { borderWidth: 1.2 },
        },
        {
          name: 'CO₂',
          type: 'boxplot',
          xAxisIndex: 1,
          yAxisIndex: 1,
          data: co2.map((v, i) => (v ? { value: v, itemStyle: { color: p.level[LEVELS[i]] } } : null)).filter((x): x is { value: number[]; itemStyle: { color: string } } => x !== null),
          boxWidth: [10, 26],
          itemStyle: { borderWidth: 1.2 },
        },
      ],
    };
  }, [data, p, axis, tooltip]);

  /* 5. split 环图 */
  const splitOption = useMemo<EChartsOption>(() => {
    const entries = (Object.keys(SPLIT_LABEL) as (keyof typeof SPLIT_LABEL)[]).map((k) => ({
      name: SPLIT_LABEL[k],
      value: data?.split[k] ?? 0,
      key: k,
    }));
    const shown = entries.filter((e) => e.value > 0);
    const list = shown.length ? shown : entries;
    const colorMap: Record<string, string> = {
      train: p.cyan,
      val: p.violet,
      test: p.amber,
      unassigned: p.faint,
    };
    return {
      animationDuration: 500,
      tooltip: { trigger: 'item', ...tooltip, formatter: '{b}：{c} 个批次（{d}%）' },
      legend: {
        bottom: 2, left: 'center', itemWidth: 8, itemHeight: 8, itemGap: 10,
        textStyle: { color: p.muted, fontSize: 10 },
      },
      series: [
        {
          type: 'pie',
          radius: ['52%', '74%'],
          center: ['50%', '44%'],
          avoidLabelOverlap: true,
          label: { show: false },
          itemStyle: { borderColor: p.panel, borderWidth: 2 },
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
    return {
      samples,
      batches,
      verifyRate: qcTotal ? (data.qc.verified ?? 0) / qcTotal : null,
      gasMean: data.domain.length
        ? data.domain.reduce((a, d) => a + (d.gas_mean ?? 0) * d.samples, 0) /
          Math.max(1, data.domain.reduce((a, d) => a + d.samples, 0))
        : null,
    };
  }, [data]);

  return (
    <div className="mx-auto max-w-[1160px] px-5 pb-14 pt-8 sm:px-6">
      <SectionHead
        eyebrow="Distribution Analysis"
        title="数据分布分析"
        desc="类别均衡、储存环境域偏移、新鲜度与 Rs / CO₂ 的统计分布，以及 train / val / test 切分占比。所有图表仅使用库内真实样本。"
        right={
          <button type="button" className="btn h-8 px-2.5 text-[11.5px]" onClick={() => void load()}>
            {loading ? <Loader2 size={12} className="animate-spin" /> : <RefreshCw size={12} />} 刷新
          </button>
        }
      />

      {error ? (
        <div className="mt-4">
          <ErrorNote message={error} onRetry={() => void load()} />
        </div>
      ) : null}

      <div className="mt-5 grid gap-3 sm:grid-cols-2 lg:grid-cols-4">
        {[
          { k: '样本总数', v: fmtInt(totals?.samples ?? 0), hint: 'ds_samples' },
          { k: '物理批次', v: fmtInt(totals?.batches ?? 0), hint: 'ds_batches' },
          { k: '核验通过率', v: totals?.verifyRate === null || totals?.verifyRate === undefined ? '--' : `${(totals.verifyRate * 100).toFixed(1)}%`, hint: 'verified / 全部' },
          { k: 'Rs 加权均值', v: totals?.gasMean === null || totals?.gasMean === undefined ? '--' : `${fmtNum(totals.gasMean, 2)} kΩ`, hint: '按环境域样本数加权' },
        ].map((s) => (
          <Panel key={s.k} className="py-3.5">
            <div className="label-xs">{s.k}</div>
            <div className="tnum mt-1 text-[20px] font-medium leading-7">{s.v}</div>
            <div className="mt-0.5 text-[9.5px] text-faint">{s.hint}</div>
          </Panel>
        ))}
      </div>

      {!hasSamples && !loading ? (
        <div className="mt-3">
          <Panel>
            <Empty
              title="库内暂无标注样本"
              desc="图表需要有真实样本才能成形；导入或上传首条样本后，此处会自动显示类别分布、域偏移与特征分布。"
            />
          </Panel>
        </div>
      ) : null}

      <div className="mt-3 grid gap-3 lg:grid-cols-2">
        <ChartPanel
          title="类别均衡"
          hint="每个食物大类的批次与样本数量"
          right={<BarChart3 size={13} className="text-emerald" />}
        >
          <EChart option={categoryOption} height={248} />
        </ChartPanel>

        <ChartPanel
          title="新鲜度分布"
          hint="按大类堆叠 fresh / sub_fresh / spoiled"
          right={<Badge className="text-faint">stacked</Badge>}
        >
          <EChart option={freshnessOption} height={248} />
        </ChartPanel>

        <ChartPanel
          title="环境域偏移"
          hint="横轴温度均值，纵轴 Rs 均值；颜色区分储存环境域"
          right={<ScatterChart size={13} className="text-cyan" />}
          height={280}
        >
          <EChart option={scatterOption} height={280} />
        </ChartPanel>

        <ChartPanel
          title="Rs / CO₂ 分布"
          hint="按新鲜度分组的分位数箱线图（min / Q1 / 中位 / Q3 / max）"
          right={<Target size={13} className="text-amber" />}
          height={300}
        >
          <EChart option={boxOption} height={300} />
        </ChartPanel>

        <ChartPanel
          title="数据集切分占比"
          hint="以物理批次为单位统计，杜绝同批次泄露"
          right={<Badge className="text-faint">split</Badge>}
          height={240}
        >
          <EChart option={splitOption} height={240} />
        </ChartPanel>

        <ChartPanel title="采集来源与质检" hint="source_client 分布与质检状态" right={<Badge className="text-faint">meta</Badge>}>
          <div className="space-y-3 px-4 py-4">
            <div>
              <div className="label-xs mb-2">来源上位机</div>
              {data?.sources.length ? (
                <div className="flex flex-wrap gap-1.5">
                  {data.sources.map((s) => (
                    <Badge key={s.source_client} className="border-line/10 text-muted">
                      {s.source_client}
                      <span className="tnum ml-1 text-ink">{s.n}</span>
                    </Badge>
                  ))}
                </div>
              ) : (
                <div className="text-[11px] text-faint">暂无样本</div>
              )}
            </div>
            <div>
              <div className="label-xs mb-2">质检状态</div>
              <div className="grid grid-cols-3 gap-2">
                {(['verified', 'pending', 'rejected'] as const).map((k) => (
                  <div key={k} className="rounded-[9px] border border-line/[0.07] bg-line/[0.02] px-2.5 py-2">
                    <div className="text-[9.5px] text-faint">
                      {k === 'verified' ? '已通过' : k === 'pending' ? '待审核' : '已剔除'}
                    </div>
                    <div className="tnum mt-0.5 text-[15px]">{fmtInt(data?.qc[k] ?? 0)}</div>
                  </div>
                ))}
              </div>
            </div>
            <div>
              <div className="label-xs mb-2">环境域样本量</div>
              <div className="space-y-1.5">
                {(data?.domain ?? []).map((d) => (
                  <div key={d.env_domain} className="flex items-center gap-2">
                    <span className="w-[68px] shrink-0 text-[10.5px] text-muted">{ENV_LABEL[d.env_domain]}</span>
                    <div className="h-1.5 flex-1 overflow-hidden rounded-full bg-line/[0.07]">
                      <div
                        className="h-full rounded-full"
                        style={{
                          width: `${Math.min(100, (d.samples / Math.max(1, ...(data?.domain ?? []).map((x) => x.samples))) * 100)}%`,
                          background: p.domain[d.env_domain],
                        }}
                      />
                    </div>
                    <span className="tnum w-8 text-right text-[10px] text-faint">{d.samples}</span>
                  </div>
                ))}
                {data && data.domain.length === 0 ? <div className="text-[11px] text-faint">暂无样本</div> : null}
              </div>
            </div>
          </div>
        </ChartPanel>
      </div>

      {loading && !data ? (
        <div className="mt-3 flex items-center justify-center gap-2 py-10 text-faint">
          <Loader2 size={14} className="animate-spin" /> 正在计算分布…
        </div>
      ) : null}
    </div>
  );
}
