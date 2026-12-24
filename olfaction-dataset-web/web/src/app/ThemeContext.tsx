import { createContext, useCallback, useContext, useLayoutEffect, useMemo, useRef, useState } from 'react';
import type { ReactNode } from 'react';
import { applyThemeToDom, runThemeWaveTransition } from '../lib/themeWaveTransition';
import type { ThemeMode } from '../lib/themeWaveTransition';

type Theme = ThemeMode;
const THEME_KEY = 'olfaction.theme';

type ThemeCtx = { theme: Theme; toggle: () => void; set: (t: Theme) => void };

const Ctx = createContext<ThemeCtx | null>(null);

function initial(): Theme {
  try {
    // 支持 ?theme=light|dark 深链（便于分享 / 截图验收），优先于本地记忆
    const q = new URLSearchParams(window.location.search).get('theme');
    if (q === 'light' || q === 'dark') return q;
    const v = localStorage.getItem(THEME_KEY);
    if (v === 'light' || v === 'dark') return v;
  } catch {
    /* ignore */
  }
  // 默认深邃石墨黑（设计规范默认态）
  return 'dark';
}

export function ThemeProvider({ children }: { children: ReactNode }) {
  const [theme, setTheme] = useState<Theme>(initial);
  const themeRef = useRef<Theme>(theme);
  themeRef.current = theme;

  useLayoutEffect(() => {
    applyThemeToDom(theme);
    try {
      localStorage.setItem(THEME_KEY, theme);
    } catch {
      /* ignore */
    }
  }, [theme]);

  const set = useCallback((next: Theme) => {
    if (next === themeRef.current) return;
    themeRef.current = next;
    runThemeWaveTransition(next, () => {
      setTheme(next);
    });
  }, []);

  const toggle = useCallback(() => {
    set(themeRef.current === 'dark' ? 'light' : 'dark');
  }, [set]);

  const value = useMemo(() => ({ theme, toggle, set }), [theme, toggle, set]);

  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}

export function useTheme(): ThemeCtx {
  const v = useContext(Ctx);
  if (!v) throw new Error('useTheme 必须在 ThemeProvider 内使用');
  return v;
}
