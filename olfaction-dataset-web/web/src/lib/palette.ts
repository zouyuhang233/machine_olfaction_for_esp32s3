import { useMemo } from 'react';
import { useTheme } from '../app/ThemeContext';

/** 把 :root 上的 CSS 变量（"9 11 14"）读成标准逗号分隔 rgb(r, g, b)，供 ECharts / Canvas2D 稳定解析 */
function readVar(name: string, fallback: string): string {
  if (typeof window === 'undefined') return fallback;
  const v = getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  if (!v) return fallback;
  const parts = v.split(/\s+/).filter(Boolean);
  if (parts.length < 3) return fallback;
  return `rgb(${parts[0]}, ${parts[1]}, ${parts[2]})`;
}

function readAlphaVar(name: string, alpha: number, fallback: string): string {
  if (typeof window === 'undefined') return fallback;
  const v = getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  if (!v) return fallback;
  const parts = v.split(/\s+/).filter(Boolean);
  if (parts.length < 3) return fallback;
  return `rgba(${parts[0]}, ${parts[1]}, ${parts[2]}, ${alpha})`;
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
    const ink = readVar('--c-ink', isDark ? '#E8ECF2' : '#0F141A');
    const muted = readVar('--c-muted', isDark ? '#8B94A3' : '#5B6470');
    const faint = readVar('--c-faint', isDark ? '#5E6775' : '#828B96');
    const panel = readVar('--c-panel', isDark ? '#11151C' : '#FFFFFF');
    const canvas = readVar('--c-canvas', isDark ? '#090B0E' : '#F6F7F9');
    const emerald = readVar('--c-emerald', isDark ? '#10B981' : '#059669');
    const cyan = readVar('--c-cyan', isDark ? '#06B6D4' : '#0891B2');
    const amber = readVar('--c-amber', isDark ? '#F5B041' : '#D97706');
    const rose = readVar('--c-rose', isDark ? '#F4728A' : '#E11D48');
    const violet = readVar('--c-violet', isDark ? '#8B7CF6' : '#7C3AED');
    return {
      isDark,
      canvas,
      panel,
      raised: readVar('--c-raised', isDark ? '#161B23' : '#FAFBFC'),
      ink,
      muted,
      faint,
      line: readAlphaVar('--c-line', isDark ? 0.12 : 0.11, isDark ? 'rgba(255,255,255,0.12)' : 'rgba(15,23,42,0.11)'),
      grid: readAlphaVar('--c-line', isDark ? 0.06 : 0.06, isDark ? 'rgba(255,255,255,0.06)' : 'rgba(15,23,42,0.06)'),
      emerald,
      cyan,
      amber,
      rose,
      violet,
      tooltipBg: isDark ? 'rgba(17, 21, 28, 0.94)' : 'rgba(255, 255, 255, 0.96)',
      tooltipBorder: readAlphaVar('--c-line', isDark ? 0.14 : 0.1, isDark ? 'rgba(255,255,255,0.14)' : 'rgba(15,23,42,0.1)'),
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
        na: isDark ? '#64748B' : '#94A3B8',
      },
      domain: {
        fridge_4c: cyan,
        room_25c: amber,
      },
    };
  }, [theme]);
}

/** 通用 ECharts 基础样式工厂：极轻盈细线与柔和字体 */
export function baseAxisStyle(p: Palette) {
  return {
    axisLine: { lineStyle: { color: p.line, width: 1 } },
    axisTick: { show: false },
    axisLabel: { color: p.muted, fontSize: 10.5 },
    splitLine: { lineStyle: { color: p.grid, type: 'dashed' as const, width: 1 } },
  };
}

export function baseTooltipStyle(p: Palette) {
  return {
    confine: true,
    backgroundColor: p.tooltipBg,
    borderColor: p.tooltipBorder,
    borderWidth: 1,
    padding: [10, 13] as [number, number],
    textStyle: { color: p.ink, fontSize: 12 },
    extraCssText:
      'backdrop-filter: blur(12px); -webkit-backdrop-filter: blur(12px); border-radius: 12px; box-shadow: 0 14px 34px -14px rgba(15,23,42,0.28);',
  };
}
