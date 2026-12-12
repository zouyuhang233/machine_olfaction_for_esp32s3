/* 全局状态与业务动作（支持云端 MySQL 同步 + 离线演示降级） */

import { SimTransport } from './sim.js';

const BASE = location.pathname.replace(/[^/]*$/, '');
const LS = {
  theme: 'olffresh.theme',
  sessions: 'olffresh.sessions',
};

const MAX_SAMPLES = 3600;
const DETECT_MS = 3200;

function read(key, fallback) {
  try {
    const raw = localStorage.getItem(key);
    return raw === null ? fallback : JSON.parse(raw);
  } catch {
    return fallback;
  }
}

function write(key, value) {
  try {
    localStorage.setItem(key, JSON.stringify(value));
  } catch { /* 隐私模式下忽略 */ }
}

export const state = {
  theme: (() => {
    const stored = read(LS.theme, null);
    return ['system', 'light', 'dark'].includes(stored) ? stored : 'system';
  })(),
  route: 'device',
  demo: true,
  mode: 'demo',
  source: null,
  presence: { ok: false, device: { online: false }, viewers: 0 },
  db: { ready: false, readings: 0, sessions: 0, lastReadingAt: null, synced: false },
  connecting: false,
  liveSend: null,
  device: { name: 'Olfaction-ESP32', fw: '1.0.0-demo', interval: 1000 },
  samples: [],
  last: null,
  lastAt: 0,
  paused: false,
  detection: {
    phase: 'idle',
    startedAt: 0,
    duration: DETECT_MS,
    progress: 0,
    aggregate: null,
    deviceResult: null,
    sessionId: null,
    reason: null,
    verdictMissing: false,
    samples: [],
  },
  sessions: Array.isArray(read(LS.sessions, [])) ? read(LS.sessions, []).slice(0, 20) : [],
  log: [],
};

/* ---------- 订阅 ---------- */

const listeners = new Set();
let queued = false;

export function subscribe(fn) {
  listeners.add(fn);
  return () => listeners.delete(fn);
}

export function emit() {
  if (queued) return;
  queued = true;
  queueMicrotask(() => {
    queued = false;
    listeners.forEach((fn) => {
      try { fn(state); } catch (error) { console.error(error); }
    });
  });
}

const logListeners = new Set();
export function subscribeLog(fn) {
  logListeners.add(fn);
  return () => logListeners.delete(fn);
}

export function log(dir, value) {
  state.log.push({ t: Date.now(), dir, text: value });
  if (state.log.length > 360) state.log.splice(0, state.log.length - 360);
  logListeners.forEach((fn) => fn(state.log));
}

/* ---------- 主题 ---------- */

export function resolvedTheme() {
  if (state.theme === 'light') return 'light';
  if (state.theme === 'dark') return 'dark';
  return window.matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light';
}

export function applyTheme() {
  const theme = resolvedTheme();
  document.documentElement.dataset.theme = theme;
  document.querySelector('meta[name="theme-color"]')?.setAttribute('content', theme === 'dark' ? '#000000' : '#F2F2F7');
}

export function setTheme(theme) {
  state.theme = theme;
  write(LS.theme, theme);
  applyTheme();
  emit();
}

export function watchSystemTheme() {
  const media = window.matchMedia('(prefers-color-scheme: dark)');
  media.addEventListener?.('change', () => {
    if (state.theme === 'system') {
      applyTheme();
      emit();
    }
  });
}

/* ---------- 演示数据源 ---------- */

export function startDemo() {
  if (state.source) return;
  state.mode = 'demo';
  state.demo = true;
  const source = new SimTransport({
    onLine: ingest,
    onState: (phase) => {
      if (phase === 'ready') {
        state.lastAt = Date.now();
        emit();
      }
    },
    onLog: log,
  });
  state.source = source;
  source.start();
  log('info', '演示数据源已启动（1 Hz）');
}

export function restartDemo() {
  if (state.mode === 'live') return false;
  state.source?.stop();
  state.source = null;
  state.samples = [];
  state.last = null;
  state.lastAt = 0;
  state.paused = false;
  clearDetectionTimers();
  resetDetectionState();
  emit();
  startDemo();
  log('info', '演示数据已重置');
  return true;
}

/* ---------- 实时链路（H5 ↔ 中继 ↔ 单片机） ---------- */

export function setPresence(presence) {
  state.presence = presence;
  if (presence && presence.db && typeof presence.db.ready === 'boolean') {
    state.db.ready = presence.db.ready;
  }
  emit();
}

export function getExportCsvUrl(minutes = 60) {
  return `${BASE}api/export.csv?minutes=${encodeURIComponent(minutes)}`;
}

export async function syncFromServer() {
  try {
    const [statsRes, sessionsRes] = await Promise.all([
      fetch(`${BASE}api/stats`, { cache: 'no-store' }),
      fetch(`${BASE}api/sessions?limit=50`, { cache: 'no-store' }),
    ]);
    if (statsRes.ok) {
      const statsData = await statsRes.json();
      if (statsData && statsData.ok) {
        state.db = {
          ready: Boolean(statsData.ready),
          readings: Number(statsData.readings || 0),
          sessions: Number(statsData.sessions || 0),
          lastReadingAt: statsData.lastReadingAt || null,
          synced: true,
        };
      }
    }
    if (sessionsRes.ok) {
      const data = await sessionsRes.json();
      if (data && data.ok && data.dbReady && Array.isArray(data.sessions)) {
        const remoteIds = new Set(data.sessions.map((item) => item.id));
        const localOnly = state.sessions.filter((item) => item.source === 'demo' && !remoteIds.has(item.id));
        state.sessions = [...data.sessions, ...localOnly]
          .sort((a, b) => (b.at || 0) - (a.at || 0))
          .slice(0, 50);
        persistSessions();
      }
    }
    emit();
  } catch { /* 离线或纯静态打开时静默降级 */ }
}

export async function loadHistoryReadings(minutes = 60) {
  try {
    const res = await fetch(`${BASE}api/readings?minutes=${encodeURIComponent(minutes)}&limit=1800`, { cache: 'no-store' });
    if (!res.ok) return;
    const data = await res.json();
    if (!data || !data.ok || !data.dbReady || !Array.isArray(data.readings) || !data.readings.length) return;
    const mapped = data.readings.map((row) => ({
      t: Number(row.t) || Date.now(),
      ms: Number(row.ms) || 0,
      temp: num(row.temp_c),
      humi: num(row.humidity_pct),
      press: num(row.pressure_hpa),
      rs: num(row.gas_kohm),
      valid: Boolean(row.valid),
      gasValid: Boolean(row.gas_valid),
      heatStable: Boolean(row.heat_stable),
      co2: num(row.co2_ppm),
      nh3: null,
      nh3Valid: false,
      chipId: num(row.chip_id),
      variant: num(row.variant_id),
      sample: Number(row.sample) || 0,
    }));
    const merged = [...mapped, ...state.samples]
      .sort((a, b) => a.t - b.t)
      .filter((item, idx, arr) => idx === 0 || item.t !== arr[idx - 1].t || item.sample !== arr[idx - 1].sample);
    state.samples = merged.slice(-MAX_SAMPLES);
    if (!state.last && state.samples.length) {
      state.last = state.samples[state.samples.length - 1];
      state.lastAt = state.last.t;
    }
    log('info', `已从云端数据库回填 ${mapped.length} 条历史数据`);
    emit();
  } catch { /* ignore */ }
}

export function setConnecting(value) {
  state.connecting = Boolean(value);
  emit();
}

export function attachLiveSend(fn) {
  state.liveSend = fn;
}

export function liveOpened() {
  state.source?.stop();
  state.source = null;
  state.mode = 'live';
  state.demo = false;
  state.connecting = false;
  state.samples = [];
  state.last = null;
  state.lastAt = Date.now();
  clearDetectionTimers();
  resetDetectionState();
  log('info', '已接入设备实时数据');
  emit();
}

export function liveClosed() {
  state.liveSend = null;
  state.connecting = false;
  if (state.mode === 'live') {
    state.mode = 'demo';
    state.demo = true;
    startDemo();
    log('info', '设备连接断开，切回演示数据');
  }
  emit();
}

export function liveMessage(text) {
  const lines = String(text).split(/\r?\n/).map((line) => line.trim()).filter(Boolean);
  for (const line of lines) {
    log('recv', line);
    let message = null;
    try {
      message = JSON.parse(line);
    } catch {
      continue;
    }
    ingest(line, message);
  }
}

function sendCommand(payload) {
  if (state.mode === 'live' && state.liveSend) {
    try {
      state.liveSend(payload);
      return Promise.resolve({ type: 'ack' });
    } catch (error) {
      return Promise.reject(error);
    }
  }
  return state.source?.send(payload) ?? Promise.resolve(null);
}

/* ---------- 设备消息 ---------- */

const num = (value) => (value === null || value === undefined ? null : Number(value));

function ingest(line, message) {
  if (!message || typeof message.type !== 'string') return;
  switch (message.type) {
    case 'hello': {
      state.device.name = message.device || state.device.name;
      state.device.fw = message.fw || state.device.fw;
      state.device.interval = Number(message.interval_ms) || 1000;
      state.lastAt = Date.now();
      break;
    }
    case 'sensor': {
      const sample = {
        t: Date.now(),
        ms: Number(message.ms) || 0,
        temp: num(message.temp_c),
        humi: num(message.humidity_pct),
        press: num(message.pressure_hpa),
        rs: num(message.gas_kohm),
        valid: Boolean(message.valid),
        gasValid: Boolean(message.gas_valid),
        heatStable: Boolean(message.heat_stable),
        co2: num(message.co2_ppm),
        nh3: num(message.nh3_rs_kohm),
        nh3Valid: Boolean(message.nh3_valid),
        chipId: num(message.chip_id),
        variant: num(message.variant_id),
        sample: Number(message.sample) || 0,
      };
      state.samples.push(sample);
      if (state.samples.length > MAX_SAMPLES) state.samples.splice(0, state.samples.length - MAX_SAMPLES);
      state.last = sample;
      state.lastAt = Date.now();
      break;
    }
    case 'detect.progress': {
      const progress = Number(message.progress);
      if (Number.isFinite(progress)) state.detection.progress = Math.max(0, Math.min(1, progress));
      break;
    }
    case 'detect.result': {
      if (verdictTimer) {
        clearTimeout(verdictTimer);
        verdictTimer = 0;
      }
      state.detection.verdictMissing = false;
      state.detection.deviceResult = {
        foodClass: message.food_class || null,
        freshness: message.freshness || null,
        confidence: Number(message.confidence),
        score: Number(message.score),
        model: message.model || null,
      };
      if (state.detection.sessionId) {
        const session = state.sessions.find((item) => item.id === state.detection.sessionId);
        if (session) {
          session.verdict = state.detection.deviceResult;
          persistSessions();
          if (session.source !== 'demo') {
            fetch(`${BASE}api/sessions/${encodeURIComponent(session.id)}`, {
              method: 'PATCH',
              headers: { 'content-type': 'application/json' },
              body: JSON.stringify({ verdict: session.verdict }),
            }).catch(() => {});
          }
        }
      }
      break;
    }
    case 'detect.session': {
      /* 设备端主动完成一次检测并推送，刷新云端记录 */
      syncFromServer();
      break;
    }
    default:
      break;
  }
  emit();
}

/* ---------- 检测采样 ---------- */

let detectTimer = 0;
let detectSampler = 0;
let verdictTimer = 0;

function clearDetectionTimers() {
  if (detectTimer) clearTimeout(detectTimer);
  if (detectSampler) clearInterval(detectSampler);
  if (verdictTimer) clearTimeout(verdictTimer);
  detectTimer = 0;
  detectSampler = 0;
  verdictTimer = 0;
}

function aggregate(samples) {
  const fields = ['temp', 'humi', 'press', 'rs', 'co2'];
  const sums = Object.fromEntries(fields.map((field) => [field, 0]));
  const counts = Object.fromEntries(fields.map((field) => [field, 0]));
  for (const sample of samples) {
    for (const field of fields) {
      const value = sample[field];
      if (Number.isFinite(value)) {
        sums[field] += value;
        counts[field] += 1;
      }
    }
  }
  return {
    temp: counts.temp ? sums.temp / counts.temp : null,
    humi: counts.humi ? sums.humi / counts.humi : null,
    press: counts.press ? sums.press / counts.press : null,
    rs: counts.rs ? sums.rs / counts.rs : null,
    co2: counts.co2 ? Math.round(sums.co2 / counts.co2) : null,
    count: samples.length,
    heatStable: samples.every((sample) => sample.heatStable),
  };
}

function resetDetectionState() {
  state.detection = {
    phase: 'idle',
    startedAt: 0,
    duration: DETECT_MS,
    progress: 0,
    aggregate: null,
    deviceResult: null,
    sessionId: null,
    reason: null,
    verdictMissing: false,
    samples: [],
  };
}

export async function startDetection() {
  if (state.detection.phase === 'sampling') return;
  if (verdictTimer) {
    clearTimeout(verdictTimer);
    verdictTimer = 0;
  }
  const startedAt = Date.now();
  state.detection = {
    phase: 'sampling',
    startedAt,
    duration: DETECT_MS,
    progress: 0,
    aggregate: null,
    deviceResult: null,
    sessionId: null,
    reason: null,
    verdictMissing: false,
    samples: [],
  };
  emit();

  sendCommand({ cmd: 'detect.start', seconds: DETECT_MS / 1000 }).catch(() => {});
  const windowEnd = startedAt + DETECT_MS;
  state.detection.samples.push(...state.samples.filter((sample) => sample.t >= startedAt));
  detectSampler = window.setInterval(() => {
    const last = state.last;
    if (last && !state.detection.samples.includes(last)) state.detection.samples.push(last);
    state.detection.progress = Math.min(1, (Date.now() - startedAt) / DETECT_MS);
    emit();
  }, 200);

  detectTimer = window.setTimeout(() => {
    clearDetectionTimers();
    const collected = state.samples.filter((sample) => sample.t >= startedAt);
    const summary = aggregate(collected);
    const session = {
      id: `s-${startedAt}`,
      deviceId: state.device.name || 'Olfaction-ESP32',
      startedAt,
      at: Date.now(),
      durationMs: DETECT_MS,
      ...summary,
      source: state.mode === 'live' ? 'live' : 'demo',
      verdict: state.detection.deviceResult,
    };
    state.sessions = [session, ...state.sessions].slice(0, 50);
    persistSessions();
    if (session.source === 'live') {
      fetch(`${BASE}api/sessions`, {
        method: 'POST',
        headers: { 'content-type': 'application/json' },
        body: JSON.stringify(session),
      }).then((res) => {
        if (res.ok) {
          session.synced = true;
          syncFromServer();
        }
      }).catch(() => {});
    }
    state.detection.phase = 'done';
    state.detection.progress = 1;
    state.detection.aggregate = summary;
    state.detection.sessionId = session.id;
    state.detection.samples = [];
    if (!collected.length) state.detection.reason = 'no_data';
    emit();

    /* 演示数据源会在 3.3 秒左右给出判决，等 3 秒再下结论 */
    if (!state.detection.deviceResult) {
      verdictTimer = window.setTimeout(() => {
        verdictTimer = 0;
        state.detection.verdictMissing = true;
        emit();
      }, 3000);
    }
  }, Math.max(0, windowEnd - Date.now()));
}

export function cancelDetection() {
  if (state.detection.phase !== 'sampling') return;
  clearDetectionTimers();
  sendCommand({ cmd: 'detect.cancel' }).catch(() => {});
  state.detection.phase = 'cancelled';
  state.detection.progress = 0;
  state.detection.samples = [];
  emit();
}

export function resetDetection() {
  clearDetectionTimers();
  resetDetectionState();
  emit();
}

/* ---------- 本机记录 ---------- */

function persistSessions() {
  write(LS.sessions, state.sessions);
}

export function clearSessions() {
  state.sessions = [];
  persistSessions();
  if (state.db.ready) {
    fetch(`${BASE}api/sessions`, { method: 'DELETE' })
      .then(() => syncFromServer())
      .catch(() => {});
  }
  emit();
}

export function removeSession(id) {
  const target = state.sessions.find((item) => item.id === id);
  state.sessions = state.sessions.filter((item) => item.id !== id);
  persistSessions();
  if (state.db.ready && target && target.source !== 'demo') {
    fetch(`${BASE}api/sessions/${encodeURIComponent(id)}`, { method: 'DELETE' })
      .then(() => syncFromServer())
      .catch(() => {});
  }
  emit();
}

/* ---------- 启动 ---------- */

export function bootstrap() {
  applyTheme();
  watchSystemTheme();
  startDemo();
}
