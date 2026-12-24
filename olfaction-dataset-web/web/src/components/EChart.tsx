import { useEffect, useLayoutEffect, useRef } from 'react';
import * as echarts from 'echarts/core';
import { BarChart, BoxplotChart, LineChart, PieChart, ScatterChart } from 'echarts/charts';
import {
  AxisPointerComponent,
  DataZoomInsideComponent,
  GridComponent,
  LegendComponent,
  MarkAreaComponent,
  MarkLineComponent,
  MarkPointComponent,
  TooltipComponent,
} from 'echarts/components';
import { CanvasRenderer } from 'echarts/renderers';
import type { EChartsOption, EChartsType } from 'echarts';

echarts.use([
  BarChart,
  LineChart,
  ScatterChart,
  BoxplotChart,
  PieChart,
  GridComponent,
  TooltipComponent,
  LegendComponent,
  MarkAreaComponent,
  MarkLineComponent,
  MarkPointComponent,
  AxisPointerComponent,
  DataZoomInsideComponent,
  CanvasRenderer,
]);

type Props = {
  option: EChartsOption;
  height?: number | string;
  className?: string;
  /** 合并或替换 option（图表类型切换时用替换避免残留 series） */
  notMerge?: boolean;
  onEvents?: Record<string, (params: unknown) => void>;
};

/** 按需注册的轻量 ECharts 封装：同步 init + setOption，跳首帧冗余 resize，卸载时干净销毁 */
export function EChart({ option, height = 240, className, notMerge = true, onEvents }: Props) {
  const host = useRef<HTMLDivElement | null>(null);
  const chart = useRef<EChartsType | null>(null);
  const latestOption = useRef(option);
  const latestNotMerge = useRef(notMerge);
  latestOption.current = option;
  latestNotMerge.current = notMerge;

  useLayoutEffect(() => {
    const el = host.current;
    if (!el) return;
    const inst = echarts.init(el, undefined, { renderer: 'canvas' }) as unknown as EChartsType;
    chart.current = inst;
    inst.setOption(latestOption.current, { notMerge: latestNotMerge.current });

    let lastW = el.clientWidth;
    let lastH = el.clientHeight;
    const ro = new ResizeObserver((entries) => {
      const rect = entries[0]?.contentRect;
      const w = Math.round(rect?.width ?? el.clientWidth);
      const h = Math.round(rect?.height ?? el.clientHeight);
      if (w === lastW && h === lastH) return;
      lastW = w;
      lastH = h;
      inst.resize();
    });
    ro.observe(el);
    return () => {
      ro.disconnect();
      inst.dispose();
      chart.current = null;
    };
  }, []);

  useLayoutEffect(() => {
    chart.current?.setOption(option, { notMerge });
  }, [option, notMerge]);

  useEffect(() => {
    const inst = chart.current;
    if (!inst || !onEvents) return;
    const entries = Object.entries(onEvents);
    for (const [name, handler] of entries) inst.on(name, handler);
    return () => {
      for (const [name, handler] of entries) inst.off(name, handler);
    };
  }, [onEvents]);

  return <div ref={host} style={{ height }} className={`w-full ${className ?? ''}`} />;
}
