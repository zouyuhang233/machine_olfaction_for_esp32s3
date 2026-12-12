/* 实时链路：轮询中继状态、拉取云端数据库历史，设备上线自动接入 WSS */

import * as store from './store.js';

const BASE = location.pathname.replace(/[^/]*$/, '');
const PRESENCE_MS = 2500;
const STATS_SYNC_MS = 15000;

let socket = null;
let pollTimer = 0;
let statsTimer = 0;
let retryTimer = 0;
let retryDelay = 1000;
let started = false;

export function startLive() {
  if (started) return;
  started = true;
  store.syncFromServer();
  store.loadHistoryReadings(60);
  poll();
  pollTimer = window.setInterval(poll, PRESENCE_MS);
  statsTimer = window.setInterval(() => {
    if (!document.hidden) store.syncFromServer();
  }, STATS_SYNC_MS);
  document.addEventListener('visibilitychange', () => {
    if (!document.hidden) store.syncFromServer();
  });
}

async function poll() {
  let data;
  try {
    const response = await fetch(`${BASE}api/presence`, { cache: 'no-store' });
    data = await response.json();
  } catch {
    store.setPresence({ ok: false, device: { online: false }, viewers: 0 });
    return;
  }
  store.setPresence(data);
  if (data.device?.online) {
    ensureSocket();
  } else if (socket && socket.readyState <= WebSocket.OPEN) {
    socket.close();
  }
}

function ensureSocket() {
  if (socket && (socket.readyState === WebSocket.CONNECTING || socket.readyState === WebSocket.OPEN)) return;
  if (retryTimer) return;

  store.setConnecting(true);
  const proto = location.protocol === 'https:' ? 'wss:' : 'ws:';
  socket = new WebSocket(`${proto}//${location.host}${BASE}ws`);

  socket.onopen = () => {
    retryDelay = 1000;
    store.setConnecting(false);
    store.attachLiveSend((payload) => socket.send(JSON.stringify(payload)));
    store.liveOpened();
    store.loadHistoryReadings(60);
    store.syncFromServer();
    socket.send(JSON.stringify({ type: 'viewer.hello', client: 'h5' }));
  };

  socket.onmessage = (event) => {
    const text = String(event.data);
    try {
      const message = JSON.parse(text);
      if (message && message.type === 'presence') {
        store.setPresence(message);
        return;
      }
      if (message && message.type === 'relay.error') {
        store.log('error', `中继：${message.error}`);
        return;
      }
    } catch { /* 非 JSON，交给 liveMessage 记录 */ }
    store.liveMessage(text);
  };

  socket.onclose = () => {
    store.attachLiveSend(null);
    store.liveClosed();
    socket = null;
    scheduleRetry();
  };

  socket.onerror = () => {
    try { socket.close(); } catch { /* ignore */ }
  };
}

function scheduleRetry() {
  if (retryTimer) return;
  retryTimer = window.setTimeout(() => {
    retryTimer = 0;
    retryDelay = Math.min(Math.round(retryDelay * 1.7), 15000);
    poll();
  }, retryDelay);
}
