import { useEffect, useRef } from 'react';
import * as echarts from 'echarts';
import type { EChartsOption, EChartsType } from 'echarts';

type Props = {
  option: EChartsOption;
  height?: number | string;
  className?: string;
  /** 合并或替换 option（图表类型切换时用替换避免残留 series） */
  notMerge?: boolean;
  onEvents?: Record<string, (params: unknown) => void>;
};

/** 轻量 ECharts 封装：自适应容器尺寸，卸载时销毁实例 */
export function EChart({ option, height = 240, className, notMerge = true, onEvents }: Props) {
  const host = useRef<HTMLDivElement | null>(null);
  const chart = useRef<EChartsType | null>(null);

  useEffect(() => {
    const el = host.current;
    if (!el) return;
    const inst = echarts.init(el, undefined, { renderer: 'canvas' });
    chart.current = inst;
    const ro = new ResizeObserver(() => inst.resize({ animation: { duration: 160 } }));
    ro.observe(el);
    return () => {
      ro.disconnect();
      inst.dispose();
      chart.current = null;
    };
  }, []);

  useEffect(() => {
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
