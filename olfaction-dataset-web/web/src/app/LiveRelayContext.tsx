import { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState } from 'react';
import type { ReactNode } from 'react';
import { useOverview } from './OverviewContext';

export type ScanOrigin = 'device' | 'web' | 'h5' | 'remote';

export type LiveSensor = {
  temp_c: number | null;
  humidity_pct: number | null;
  pressure_hpa: number | null;
  gas_kohm: number | null;
  co2_ppm: number | null;
  heat_stable: boolean;
  gas_valid: boolean;
  at: number;
};

export type ScanSessionSummary = {
  temp_c: number | null;
  humidity_pct: number | null;
  pressure_hpa: number | null;
  gas_kohm: number | null;
  co2_ppm: number | null;
  sample_count: number;
  duration_ms: number;
  origin: ScanOrigin;
  at: number;
};

export type LiveScanState = {
  status: 'idle' | 'scanning' | 'done';
  origin: ScanOrigin | null;
  progress: number; // 0..1
  durationMs: number;
  startedAt: number;
  /** 每次收到新扫描（本端触发或单片机/H5广播）递增，驱动 3D 核心爆发脉冲 */
  scanSeq: number;
  /** 每次扫描完成递增，驱动 3D 完成终波 */
  doneSeq: number;
  lastSession: ScanSessionSummary | null;
};

type LiveRelayCtx = {
  wsConnected: boolean;
  deviceOnline: boolean;
  liveSensor: LiveSensor | null;
  scan: LiveScanState;
  /** 向真机下发真实嗅觉扫描指令（online 时经 WSS 发给 ESP32-S3；离线时返回 sent: false） */
  triggerScan: (seconds?: number) => { sent: boolean; reason?: 'offline' | 'busy' };
  cancelScan: () => void;
};

const Ctx = createContext<LiveRelayCtx | null>(null);

function parseOrigin(raw: unknown): ScanOrigin {
  if (raw === 'device' || raw === 'web' || raw === 'h5') return raw;
  return 'remote';
}

function toFinite(v: unknown): number | null {
  const n = typeof v === 'number' ? v : Number(v);
  return Number.isFinite(n) ? n : null;
}

function buildRelayWsUrl(): string | null {
  if (typeof window === 'undefined') return null;
  const proto = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
  return `${proto}//${window.location.host}/host-h5/ws`;
}

export function LiveRelayProvider({ children }: { children: ReactNode }) {
  const { data: overview, refresh: refreshOverview } = useOverview();
  const [wsConnected, setWsConnected] = useState(false);
  const [relayOnline, setRelayOnline] = useState<boolean | null>(null);
  const [liveSensor, setLiveSensor] = useState<LiveSensor | null>(null);
  const [scan, setScan] = useState<LiveScanState>({
    status: 'idle',
    origin: null,
    progress: 0,
    durationMs: 3200,
    startedAt: 0,
    scanSeq: 0,
    doneSeq: 0,
    lastSession: null,
  });

  const wsRef = useRef<WebSocket | null>(null);
  const doneClearTimerRef = useRef<number>(0);
  const watchdogTimerRef = useRef<number>(0);
  const scanRef = useRef(scan);
  scanRef.current = scan;

  const deviceOnline = relayOnline !== null ? relayOnline : Boolean(overview?.device?.online);

  const clearTimers = useCallback(() => {
    if (doneClearTimerRef.current) {
      window.clearTimeout(doneClearTimerRef.current);
      doneClearTimerRef.current = 0;
    }
    if (watchdogTimerRef.current) {
      window.clearTimeout(watchdogTimerRef.current);
      watchdogTimerRef.current = 0;
    }
  }, []);

  // 扫描进行中用轻量 RAF 平滑内插进度条（真实进度包每 220ms 校准，UI 绝不卡顿跳变）
  useEffect(() => {
    if (scan.status !== 'scanning' || !scan.startedAt) return undefined;
    let raf = 0;
    const tick = () => {
      const cur = scanRef.current;
      if (cur.status !== 'scanning') return;
      const elapsed = Date.now() - cur.startedAt;
      const est = Math.min(0.97, Math.max(0, elapsed / Math.max(1000, cur.durationMs)));
      setScan((prev) => {
        if (prev.status !== 'scanning') return prev;
        // 仅向前平滑推进，不倒退
        const next = Math.max(prev.progress, est);
        if (Math.abs(next - prev.progress) < 0.008) return prev;
        return { ...prev, progress: next };
      });
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(raf);
  }, [scan.status, scan.startedAt]);

  useEffect(() => {
    const url = buildRelayWsUrl();
    if (!url) return undefined;

    let alive = true;
    let reconnectTimer = 0;
    let backoff = 1500;

    const armWatchdog = (durationMs: number) => {
      if (watchdogTimerRef.current) window.clearTimeout(watchdogTimerRef.current);
      watchdogTimerRef.current = window.setTimeout(() => {
        setScan((prev) =>
          prev.status === 'scanning' ? { ...prev, status: 'idle', progress: 0 } : prev,
        );
      }, Math.max(6000, durationMs + 4500));
    };

    const connect = () => {
      if (!alive) return;
      let ws: WebSocket;
      try {
        ws = new WebSocket(url);
      } catch {
        reconnectTimer = window.setTimeout(connect, backoff);
        backoff = Math.min(12000, Math.round(backoff * 1.6));
        return;
      }
      wsRef.current = ws;

      ws.onopen = () => {
        if (!alive) return;
        backoff = 1500;
        setWsConnected(true);
        try {
          ws.send(JSON.stringify({ type: 'viewer.hello', client: 'olfaction-web' }));
        } catch { /* ignore */ }
      };

      ws.onmessage = (ev) => {
        if (!alive || typeof ev.data !== 'string') return;
        let msg: Record<string, unknown>;
        try {
          msg = JSON.parse(ev.data) as Record<string, unknown>;
        } catch {
          return;
        }
        const type = msg.type;
        if (type === 'presence') {
          const dev = msg.device as { online?: boolean } | undefined;
          const onlineNow = Boolean(dev?.online);
          setRelayOnline(onlineNow);
          if (!onlineNow) {
            setScan((prev) =>
              prev.status === 'scanning' ? { ...prev, status: 'idle', progress: 0 } : prev,
            );
          }
          return;
        }

        if (type === 'sensor') {
          setRelayOnline(true);
          setLiveSensor({
            temp_c: toFinite(msg.t ?? msg.temp_c),
            humidity_pct: toFinite(msg.h ?? msg.humidity_pct),
            pressure_hpa: toFinite(msg.p ?? msg.pressure_hpa),
            gas_kohm: toFinite(msg.rs ?? msg.gas_kohm),
            co2_ppm: toFinite(msg.co2_ppm ?? msg.co2),
            heat_stable: Boolean(msg.heat_stable ?? msg.stable),
            gas_valid: Boolean(msg.gas_valid ?? msg.valid),
            at: Date.now(),
          });
          return;
        }

        if (type === 'detect.started') {
          const durationMs = Math.max(1000, Math.min(30000, Number(msg.duration_ms) || 3200));
          const origin = parseOrigin(msg.origin);
          if (doneClearTimerRef.current) {
            window.clearTimeout(doneClearTimerRef.current);
            doneClearTimerRef.current = 0;
          }
          armWatchdog(durationMs);
          setScan((prev) => {
            // 若本端刚刚乐观启动（1.2s 内），保持连贯进度不二次重置跳闪
            const sameBurst =
              prev.status === 'scanning' &&
              prev.origin === origin &&
              Date.now() - prev.startedAt < 1200;
            return {
              ...prev,
              status: 'scanning',
              origin,
              durationMs,
              startedAt: sameBurst ? prev.startedAt : Date.now(),
              progress: sameBurst ? prev.progress : 0.02,
              scanSeq: sameBurst ? prev.scanSeq : prev.scanSeq + 1,
            };
          });
          return;
        }

        if (type === 'detect.progress') {
          const p = toFinite(msg.progress);
          const origin = msg.origin ? parseOrigin(msg.origin) : null;
          if (p === null) return;
          setScan((prev) => {
            if (prev.status !== 'scanning') {
              // 若错过了 started 包但收到了 progress 包，立即切入扫描态同步 3D 动效
              armWatchdog(3200);
              return {
                ...prev,
                status: 'scanning',
                origin: origin ?? 'device',
                durationMs: 3200,
                startedAt: Date.now() - Math.round(p * 3200),
                progress: Math.max(0, Math.min(0.99, p)),
                scanSeq: prev.scanSeq + 1,
              };
            }
            return {
              ...prev,
              origin: origin ?? prev.origin,
              progress: Math.max(prev.progress, Math.min(0.99, p)),
            };
          });
          return;
        }

        if (type === 'detect.session') {
          if (watchdogTimerRef.current) {
            window.clearTimeout(watchdogTimerRef.current);
            watchdogTimerRef.current = 0;
          }
          const summary: ScanSessionSummary = {
            temp_c: toFinite(msg.temp_c),
            humidity_pct: toFinite(msg.humidity_pct),
            pressure_hpa: toFinite(msg.pressure_hpa),
            gas_kohm: toFinite(msg.gas_kohm),
            co2_ppm: toFinite(msg.co2_ppm),
            sample_count: Number(msg.sample_count) || 1,
            duration_ms: Number(msg.duration_ms) || 3200,
            origin: parseOrigin(msg.origin),
            at: Date.now(),
          };
          setScan((prev) => ({
            ...prev,
            status: 'done',
            origin: summary.origin,
            progress: 1,
            doneSeq: prev.doneSeq + 1,
            lastSession: summary,
          }));
          // 刷新首页统计（数据库记录数等）
          void refreshOverview();
          if (doneClearTimerRef.current) window.clearTimeout(doneClearTimerRef.current);
          doneClearTimerRef.current = window.setTimeout(() => {
            setScan((prev) => (prev.status === 'done' ? { ...prev, status: 'idle', progress: 0 } : prev));
          }, 5200);
          return;
        }

        if (type === 'detect.cancelled') {
          clearTimers();
          setScan((prev) => ({
            ...prev,
            status: 'idle',
            progress: 0,
          }));
        }
      };

      ws.onclose = () => {
        if (!alive) return;
        setWsConnected(false);
        if (wsRef.current === ws) wsRef.current = null;
        reconnectTimer = window.setTimeout(connect, backoff);
        backoff = Math.min(12000, Math.round(backoff * 1.6));
      };

      ws.onerror = () => {
        try { ws.close(); } catch { /* ignore */ }
      };
    };

    connect();
    return () => {
      alive = false;
      clearTimers();
      if (reconnectTimer) window.clearTimeout(reconnectTimer);
      try { wsRef.current?.close(); } catch { /* ignore */ }
      wsRef.current = null;
    };
  }, [clearTimers, refreshOverview]);

  const triggerScan = useCallback((seconds = 3.2): { sent: boolean; reason?: 'offline' | 'busy' } => {
    if (scanRef.current.status === 'scanning') {
      return { sent: false, reason: 'busy' };
    }
    const ws = wsRef.current;
    if (!ws || ws.readyState !== WebSocket.OPEN || !deviceOnline) {
      return { sent: false, reason: 'offline' };
    }
    const durationMs = Math.round(seconds * 1000);
    try {
      ws.send(JSON.stringify({ cmd: 'detect.start', seconds, origin: 'web' }));
    } catch {
      return { sent: false, reason: 'offline' };
    }
    // 乐观进入扫描态，0ms 驱动 3D 核心开始脉冲，设备确认后无缝对齐
    if (doneClearTimerRef.current) {
      window.clearTimeout(doneClearTimerRef.current);
      doneClearTimerRef.current = 0;
    }
    if (watchdogTimerRef.current) window.clearTimeout(watchdogTimerRef.current);
    watchdogTimerRef.current = window.setTimeout(() => {
      setScan((prev) =>
        prev.status === 'scanning' ? { ...prev, status: 'idle', progress: 0 } : prev,
      );
    }, durationMs + 5000);

    setScan((prev) => ({
      ...prev,
      status: 'scanning',
      origin: 'web',
      durationMs,
      startedAt: Date.now(),
      progress: 0.02,
      scanSeq: prev.scanSeq + 1,
    }));
    return { sent: true };
  }, [deviceOnline]);

  const cancelScan = useCallback(() => {
    const ws = wsRef.current;
    if (ws && ws.readyState === WebSocket.OPEN) {
      try {
        ws.send(JSON.stringify({ cmd: 'detect.cancel', origin: 'web' }));
      } catch { /* ignore */ }
    }
    clearTimers();
    setScan((prev) => ({ ...prev, status: 'idle', progress: 0 }));
  }, [clearTimers]);

  const value = useMemo<LiveRelayCtx>(
    () => ({ wsConnected, deviceOnline, liveSensor, scan, triggerScan, cancelScan }),
    [wsConnected, deviceOnline, liveSensor, scan, triggerScan, cancelScan],
  );

  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}

export function useLiveRelay(): LiveRelayCtx {
  const v = useContext(Ctx);
  if (!v) throw new Error('useLiveRelay 必须在 LiveRelayProvider 内使用');
  return v;
}
