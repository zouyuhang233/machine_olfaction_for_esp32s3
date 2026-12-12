import { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState } from 'react';
import type { ReactNode } from 'react';
import { apiGet } from '../lib/api';
import type { Overview } from '../lib/types';

type OverviewCtx = {
  data: Overview | null;
  loading: boolean;
  error: string | null;
  lastUpdated: number | null;
  refresh: () => Promise<void>;
};

const Ctx = createContext<OverviewCtx | null>(null);

const POLL_MS = 8000;

/** 首页统计与设备在线态的全局轮询源（导航栏设备胶囊也复用它） */
export function OverviewProvider({ children }: { children: ReactNode }) {
  const [data, setData] = useState<Overview | null>(null);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);
  const [lastUpdated, setLastUpdated] = useState<number | null>(null);
  const inFlight = useRef(false);

  const refresh = useCallback(async () => {
    if (inFlight.current) return;
    inFlight.current = true;
    try {
      const res = await apiGet<Overview>('/overview');
      setData(res);
      setError(null);
      setLastUpdated(Date.now());
    } catch (err) {
      setError((err as Error).message || '统计接口不可用');
    } finally {
      inFlight.current = false;
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    void refresh();
    const timer = window.setInterval(() => {
      if (document.visibilityState === 'visible') void refresh();
    }, POLL_MS);
    const onVisible = () => {
      if (document.visibilityState === 'visible') void refresh();
    };
    document.addEventListener('visibilitychange', onVisible);
    return () => {
      window.clearInterval(timer);
      document.removeEventListener('visibilitychange', onVisible);
    };
  }, [refresh]);

  const value = useMemo<OverviewCtx>(
    () => ({ data, loading, error, lastUpdated, refresh }),
    [data, loading, error, lastUpdated, refresh],
  );

  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}

export function useOverview(): OverviewCtx {
  const v = useContext(Ctx);
  if (!v) throw new Error('useOverview 必须在 OverviewProvider 内使用');
  return v;
}
