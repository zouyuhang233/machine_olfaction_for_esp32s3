const http = require('http');
const crypto = require('crypto');
const { WebSocketServer } = require('ws');

const PORT = Number(process.env.PORT || 3015);
const TOKEN = process.env.RELAY_TOKEN || '';
const HOST = process.env.HOST || '127.0.0.1';
const MAX_LINE = 16 * 1024;
/* 只允许网页端下发这几条命令；其它一切（含任意透传字符串）直接拒绝。 */
const VIEWER_CMD_WHITELIST = new Set(['detect.start', 'detect.cancel']);

if (!TOKEN) {
  console.warn('[relay] RELAY_TOKEN 为空：设备端连接将被拒绝');
}

let device = null; // { ws, id, since, lastSeen, remote }
let lastSensor = null;
let lastViewerAt = null;
let deviceSince = null;
const viewers = new Map(); // ws -> { since, remote }

function nowIso() {
  return new Date().toISOString();
}

function presence() {
  return {
    ok: true,
    now: Date.now(),
    device: device
      ? {
        online: true,
        id: device.id,
        since: device.since,
        lastSeen: device.lastSeen,
        remote: device.remote,
      }
      : { online: false, lastSeen: deviceSince },
    viewers: viewers.size,
    viewerSince: viewers.size ? Math.min(...[...viewers.values()].map((v) => v.since)) : null,
    lastViewerAt,
  };
}

function json(res, status, body) {
  const payload = JSON.stringify(body);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'cache-control': 'no-store',
    'access-control-allow-origin': '*',
    'content-length': Buffer.byteLength(payload),
  });
  res.end(payload);
}

const server = http.createServer((req, res) => {
  const url = new URL(req.url, 'http://localhost');
  if (req.method === 'GET' && url.pathname === '/api/presence') {
    json(res, 200, presence());
    return;
  }
  if (req.method === 'GET' && url.pathname === '/api/health') {
    json(res, 200, { ok: true, uptime: process.uptime(), viewers: viewers.size, device: Boolean(device) });
    return;
  }
  json(res, 404, { ok: false, error: 'not_found' });
});

const viewerWss = new WebSocketServer({ noServer: true, maxPayload: MAX_LINE });
const deviceWss = new WebSocketServer({ noServer: true, maxPayload: MAX_LINE });

server.on('upgrade', (req, socket, head) => {
  const url = new URL(req.url, 'http://localhost');
  if (url.pathname === '/ws') {
    viewerWss.handleUpgrade(req, socket, head, (ws) => viewerWss.emit('connection', ws, req));
  } else if (url.pathname === '/device') {
    deviceWss.handleUpgrade(req, socket, head, (ws) => deviceWss.emit('connection', ws, req));
  } else {
    socket.destroy();
  }
});

function send(ws, data) {
  if (!ws || ws.readyState !== 1) return;
  try {
    ws.send(typeof data === 'string' ? data : JSON.stringify(data));
  } catch (error) {
    console.warn('[relay] send failed', error.message);
  }
}

function broadcast(data) {
  viewers.forEach((_meta, ws) => send(ws, data));
}

function notifyDeviceViewers() {
  if (!device) return;
  send(device.ws, { type: 'viewer', state: viewers.size ? 'connected' : 'idle', count: viewers.size });
}

function dropDevice(code, reason) {
  if (!device) return;
  const old = device.ws;
  deviceSince = device.lastSeen;
  device = null;
  try {
    old.close(code, reason);
  } catch { /* ignore */ }
  broadcast({ type: 'presence', ...presence() });
}

function handleDeviceLine(line) {
  let message = null;
  try {
    message = JSON.parse(line);
  } catch {
    return;
  }
  if (message.type === 'hello') {
    if (device) {
      device.id = String(message.device || device.id || 'Olfaction-ESP32');
    }
    lastSensor = null;
    return;
  }
  if (message.type === 'sensor') {
    lastSensor = line;
  }
  broadcast(line);
}

deviceWss.on('connection', (ws, req) => {
  const url = new URL(req.url, 'http://localhost');
  const token = url.searchParams.get('token') || req.headers['x-relay-token'] || '';
  /* 未配置 RELAY_TOKEN 时默认拒绝：否则任何人都能把设备接进来。 */
  if (!TOKEN || token !== TOKEN) {
    send(ws, { type: 'relay.error', error: 'bad_token' });
    ws.close(4001, 'bad token');
    return;
  }
  const id = String(url.searchParams.get('id') || 'Olfaction-ESP32');
  if (device) {
    dropDevice(4002, 'replaced');
  }
  device = {
    ws,
    id,
    since: Date.now(),
    lastSeen: Date.now(),
    remote: req.socket.remoteAddress,
  };
  console.log(`[relay] device online id=${id} remote=${device.remote}`);
  send(ws, { type: 'relay.ready', id, time: nowIso(), viewers: viewers.size });
  broadcast({ type: 'presence', ...presence() });
  notifyDeviceViewers();

  ws.on('message', (data) => {
    if (!device || device.ws !== ws) return;
    device.lastSeen = Date.now();
    const text = data.toString('utf8').trim();
    if (!text) return;
    for (const line of text.split(/\r?\n/)) {
      if (line.length && line.length <= MAX_LINE) handleDeviceLine(line);
    }
  });

  ws.on('close', () => {
    if (device && device.ws === ws) {
      console.log('[relay] device offline');
      deviceSince = device.lastSeen;
      device = null;
      lastSensor = null;
      broadcast({ type: 'presence', ...presence() });
    }
  });

  ws.on('error', (error) => console.warn('[relay] device ws error', error.message));

  const ping = setInterval(() => {
    if (ws.readyState !== 1) {
      clearInterval(ping);
      return;
    }
    try { ws.ping(); } catch { clearInterval(ping); }
  }, 30000);
  ws.on('close', () => clearInterval(ping));
});

viewerWss.on('connection', (ws, req) => {
  viewers.set(ws, { since: Date.now(), remote: req.socket.remoteAddress });
  lastViewerAt = Date.now();
  console.log(`[relay] viewer online total=${viewers.size}`);
  send(ws, { type: 'presence', ...presence() });
  if (lastSensor) send(ws, lastSensor);
  notifyDeviceViewers();

  ws.on('message', (data) => {
    const text = data.toString('utf8').trim();
    if (!text) return;
    if (text.length > MAX_LINE) return;
    let message;
    try {
      message = JSON.parse(text);
    } catch {
      return;
    }
    if (message && message.type === 'viewer.hello') return;
    if (!device) {
      send(ws, { type: 'relay.error', error: 'device_offline' });
      return;
    }
    /* 白名单：网页端只能触发检测开始/取消，不能借中继下发任意命令。 */
    const cmd = message && typeof message.cmd === 'string' ? message.cmd : '';
    if (!VIEWER_CMD_WHITELIST.has(cmd)) {
      send(ws, { type: 'relay.error', error: 'cmd_not_allowed', cmd });
      return;
    }
    send(device.ws, text);
  });

  ws.on('close', () => {
    viewers.delete(ws);
    console.log(`[relay] viewer offline total=${viewers.size}`);
    notifyDeviceViewers();
    broadcast({ type: 'presence', ...presence() });
  });

  ws.on('error', (error) => console.warn('[relay] viewer ws error', error.message));

  const ping = setInterval(() => {
    if (ws.readyState !== 1) {
      clearInterval(ping);
      return;
    }
    try { ws.ping(); } catch { clearInterval(ping); }
  }, 30000);
  ws.on('close', () => clearInterval(ping));
});

server.listen(PORT, HOST, () => {
  console.log(`[relay] listening ${HOST}:${PORT} token=${TOKEN ? 'set' : 'empty'}`);
});

process.on('SIGTERM', () => {
  console.log('[relay] shutting down');
  server.close(() => process.exit(0));
});
