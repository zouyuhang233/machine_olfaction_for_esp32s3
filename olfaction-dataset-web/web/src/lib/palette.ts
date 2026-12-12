import { useMemo } from 'react';
import { useTheme } from '../app/ThemeContext';

/** 把 :root 上的 CSS 变量（"9 11 14"）读成 rgb() 字符串，供 ECharts 使用 */
function readVar(name: string, fallback: string): string {
  if (typeof window === 'undefined') return fallback;
  const v = getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  if (!v) return fallback;
  return `rgb(${v.replace(/\s+/g, ' ')})`;
}

function readAlphaVar(name: string, alpha: number, fallback: string): string {
  if (typeof window === 'undefined') return fallback;
  const v = getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  if (!v) return fallback;
  return `rgba(${v.replace(/\s+/g, ' ')}, ${alpha})`;
}

export type Palette = {
  isDark: boolean;
  canvas: string;
  panel: string;
  raised: string;
  ink: string;
  muted: string;
  faint: string;
  line: string;
  grid: string;
  emerald: string;
  cyan: string;
  amber: string;
  rose: string;
  violet: string;
  tooltipBg: string;
  tooltipBorder: string;
  /** 类别固定色：保持跨图表语义一致 */
  cat: Record<string, string>;
  level: Record<string, string>;
  domain: Record<string, string>;
};

export function usePalette(): Palette {
  const { theme } = useTheme();
  return useMemo<Palette>(() => {
    const isDark = theme === 'dark';
    const ink = readVar('--c-ink', '#E8ECF2');
    const muted = readVar('--c-muted', '#8B94A3');
    const faint = readVar('--c-faint', '#5E6775');
    const panel = readVar('--c-panel', '#11151C');
    const canvas = readVar('--c-canvas', '#090B0E');
    const emerald = readVar('--c-emerald', '#10B981');
    const cyan = readVar('--c-cyan', '#06B6D4');
    const amber = readVar('--c-amber', '#F5B041');
    const rose = readVar('--c-rose', '#F4728A');
    const violet = readVar('--c-violet', '#8B7CF6');
    return {
      isDark,
      canvas,
      panel,
      raised: readVar('--c-raised', '#161B23'),
      ink,
      muted,
      faint,
      line: readAlphaVar('--c-line', 0.12, 'rgba(255,255,255,0.12)'),
      grid: readAlphaVar('--c-line', isDark ? 0.07 : 0.08, 'rgba(255,255,255,0.07)'),
      emerald,
      cyan,
      amber,
      rose,
      violet,
      tooltipBg: isDark ? 'rgba(17,21,28,0.96)' : 'rgba(255,255,255,0.98)',
      tooltipBorder: readAlphaVar('--c-line', isDark ? 0.16 : 0.12, 'rgba(255,255,255,0.16)'),
      cat: {
        meat: rose,
        fruit: amber,
        vegetable: emerald,
        blank: faint,
        mixed: violet,
      },
      level: {
        fresh: emerald,
        sub_fresh: amber,
        spoiled: rose,
        na: faint,
      },
      domain: {
        fridge_4c: cyan,
        room_25c: amber,
        chamber: violet,
        mixed_odor: rose,
      },
    };
  }, [theme]);
}

/** 通用 ECharts 基础样式工厂 */
export function baseAxisStyle(p: Palette) {
  return {
    axisLine: { lineStyle: { color: p.line } },
    axisTick: { show: false },
    axisLabel: { color: p.muted, fontSize: 10.5, fontFamily: 'JetBrains Mono, monospace' },
    splitLine: { lineStyle: { color: p.grid, type: 'dashed' as const } },
  };
}

export function baseTooltipStyle(p: Palette) {
  return {
    backgroundColor: p.tooltipBg,
    borderColor: p.tooltipBorder,
    borderWidth: 1,
    padding: [8, 11] as [number, number],
    textStyle: { color: p.ink, fontSize: 11.5 },
    extraCssText: 'backdrop-filter: blur(8px); border-radius: 8px; box-shadow: 0 12px 32px -18px rgba(0,0,0,.7);',
  };
}
