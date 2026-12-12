'use strict';

const http = require('http');
const { WebSocketServer } = require('ws');
const db = require('./db');

const PORT = Number(process.env.PORT || 3015);
const TOKEN = process.env.RELAY_TOKEN || '';
const HOST = process.env.HOST || '127.0.0.1';
const MAX_LINE = 16 * 1024;
const MAX_BODY = 64 * 1024;
/* 只允许网页端下发这几条命令；其它一切（含任意透传字符串）直接拒绝。 */
const VIEWER_CMD_WHITELIST = new Set(['detect.start', 'detect.cancel']);

if (!TOKEN) {
  console.warn('[relay] RELAY_TOKEN 为空：设备端连接将被拒绝');
}

let device = null; // { ws, id, fw, since, lastSeen, remote }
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
        fw: device.fw || null,
        since: device.since,
        lastSeen: device.lastSeen,
        remote: device.remote,
      }
      : { online: false, lastSeen: deviceSince },
    viewers: viewers.size,
    viewerSince: viewers.size ? Math.min(...[...viewers.values()].map((v) => v.since)) : null,
    lastViewerAt,
    db: db.status(),
  };
}

function setCors(res) {
  res.setHeader('access-control-allow-origin', '*');
  res.setHeader('access-control-allow-methods', 'GET, POST, PATCH, DELETE, OPTIONS');
  res.setHeader('access-control-allow-headers', 'content-type');
}

function json(res, status, body) {
  const payload = JSON.stringify(body);
  setCors(res);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'cache-control': 'no-store',
    'content-length': Buffer.byteLength(payload),
  });
  res.end(payload);
}

function readJsonBody(req) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let total = 0;
    req.on('data', (chunk) => {
      total += chunk.length;
      if (total > MAX_BODY) {
        reject(new Error('body_too_large'));
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => {
      if (!chunks.length) {
        resolve({});
        return;
      }
      try {
        resolve(JSON.parse(Buffer.concat(chunks).toString('utf8')));
      } catch {
        reject(new Error('invalid_json'));
      }
    });
    req.on('error', reject);
  });
}

function csvCell(v) {
  if (v === null || v === undefined) return '';
  const s = String(v);
  if (/[",\r\n]/.test(s)) return `"${s.replace(/"/g, '""')}"`;
  return s;
}

async function handleHttp(req, res) {
  const url = new URL(req.url, 'http://localhost');
  const pathname = url.pathname;

  if (req.method === 'OPTIONS') {
    setCors(res);
    res.writeHead(204);
    res.end();
    return;
  }

  if (req.method === 'GET' && pathname === '/api/presence') {
    json(res, 200, presence());
    return;
  }

  if (req.method === 'GET' && pathname === '/api/health') {
    json(res, 200, {
      ok: true,
      uptime: process.uptime(),
      viewers: viewers.size,
      device: Boolean(device),
      dbReady: db.isReady(),
    });
    return;
  }

  if (req.method === 'GET' && pathname === '/api/stats') {
    const stats = await db.getStats();
    json(res, 200, { ok: true, ...stats });
    return;
  }

  if (req.method === 'GET' && pathname === '/api/readings') {
    if (!db.isReady()) {
      json(res, 200, { ok: true, dbReady: false, total: 0, readings: [] });
      return;
    }
    const minutes = Number(url.searchParams.get('minutes') || 60);
    const limit = Number(url.searchParams.get('limit') || 1800);
    const since = Number(url.searchParams.get('since') || 0);
    const deviceId = url.searchParams.get('device') || '';
    const result = await db.queryReadings({ deviceId, minutes, limit, since });
    json(res, 200, { ok: true, dbReady: true, total: result.total, readings: result.rows });
    return;
  }

  if (req.method === 'GET' && pathname === '/api/export.csv') {
    if (!db.isReady()) {
      json(res, 503, { ok: false, error: 'db_unavailable' });
      return;
    }
    const minutes = Number(url.searchParams.get('minutes') || 60);
    const deviceId = url.searchParams.get('device') || '';
    const result = await db.queryReadings({ deviceId, minutes, limit: 5000 });
    const header = [
      'id', 'device_id', 'iso_time', 'recorded_at_ms', 'device_ms', 'sample_seq',
      'temp_c', 'humidity_pct', 'pressure_hpa', 'gas_kohm',
      'co2_ppm', 'scd41_temp_c', 'scd41_humi_pct',
      'valid', 'gas_valid', 'heat_stable', 'scd41_present', 'scd41_valid',
    ];
    const lines = [header.join(',')];
    for (const r of result.rows) {
      lines.push([
        r.id, r.device_id, new Date(r.t).toISOString(), r.t, r.ms, r.sample,
        r.temp_c, r.humidity_pct, r.pressure_hpa, r.gas_kohm,
        r.co2_ppm, r.scd41_temp_c, r.scd41_humi_pct,
        r.valid ? 1 : 0, r.gas_valid ? 1 : 0, r.heat_stable ? 1 : 0,
        r.scd41_present ? 1 : 0, r.scd41_valid ? 1 : 0,
      ].map(csvCell).join(','));
    }
    const body = `\uFEFF${lines.join('\r\n')}\r\n`;
    setCors(res);
    res.writeHead(200, {
      'content-type': 'text/csv; charset=utf-8',
      'content-disposition': `attachment; filename="olfaction_${minutes}m_${Date.now()}.csv"`,
      'cache-control': 'no-store',
      'content-length': Buffer.byteLength(body),
    });
    res.end(body);
    return;
  }

  if (req.method === 'GET' && pathname === '/api/sessions') {
    if (!db.isReady()) {
      json(res, 200, { ok: true, dbReady: false, sessions: [] });
      return;
    }
    const limit = Number(url.searchParams.get('limit') || 50);
    const deviceId = url.searchParams.get('device') || '';
    const sessions = await db.listSessions({ deviceId, limit });
    json(res, 200, { ok: true, dbReady: true, sessions });
    return;
  }

  if (req.method === 'POST' && pathname === '/api/sessions') {
    if (!db.isReady()) {
      json(res, 503, { ok: false, error: 'db_unavailable' });
      return;
    }
    const body = await readJsonBody(req);
    if (body.source === 'demo') {
      json(res, 400, { ok: false, error: 'demo_not_persisted' });
      return;
    }
    const saved = await db.upsertSession({
      ...body,
      deviceId: body.deviceId || body.device_id || device?.id || 'Olfaction-ESP32',
    });
    json(res, 201, { ok: true, session: saved });
    return;
  }

  const sessionMatch = pathname.match(/^\/api\/sessions\/([^/]+)$/);
  if (sessionMatch) {
    if (!db.isReady()) {
      json(res, 503, { ok: false, error: 'db_unavailable' });
      return;
    }
    const id = decodeURIComponent(sessionMatch[1]);
    if (req.method === 'DELETE') {
      const deleted = await db.deleteSession(id);
      json(res, 200, { ok: true, deleted });
      return;
    }
    if (req.method === 'PATCH') {
      const body = await readJsonBody(req);
      const saved = await db.upsertSession({ ...body, id });
      json(res, 200, { ok: true, session: saved });
      return;
    }
  }

  if (req.method === 'DELETE' && pathname === '/api/sessions') {
    if (!db.isReady()) {
      json(res, 503, { ok: false, error: 'db_unavailable' });
      return;
    }
    const deviceId = url.searchParams.get('device') || '';
    const deleted = await db.clearSessions(deviceId);
    json(res, 200, { ok: true, deleted });
    return;
  }

  json(res, 404, { ok: false, error: 'not_found' });
}

const server = http.createServer((req, res) => {
  handleHttp(req, res).catch((err) => {
    const code = err.message === 'invalid_json' ? 400 : err.message === 'body_too_large' ? 413 : 500;
    console.warn('[relay] http error:', err.message);
    if (!res.headersSent) {
      json(res, code, { ok: false, error: err.message });
    }
  });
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
  const oldId = device.id;
  deviceSince = device.lastSeen;
  device = null;
  try {
    old.close(code, reason);
  } catch { /* ignore */ }
  db.insertDeviceEvent(oldId, 'replaced', { detail: reason }).catch(() => {});
  broadcast({ type: 'presence', ...presence() });
}

function handleDeviceLine(line) {
  let message = null;
  try {
    message = JSON.parse(line);
  } catch {
    return;
  }
  const deviceId = device ? device.id : 'Olfaction-ESP32';
  const now = Date.now();

  if (message.type === 'hello') {
    if (device) {
      device.id = String(message.device || device.id || 'Olfaction-ESP32');
      device.fw = message.fw ? String(message.fw) : device.fw;
    }
    lastSensor = null;
    db.insertDeviceEvent(device ? device.id : deviceId, 'hello', {
      fw: message.fw ? String(message.fw) : null,
      remoteIp: device ? device.remote : null,
      detail: `interval=${message.interval_ms || 1000}`,
    }).catch(() => {});
    broadcast(line);
    return;
  }

  if (message.type === 'sensor') {
    lastSensor = line;
    db.insertReading(deviceId, message, now).catch(() => {});
  } else if (message.type === 'detect.session') {
    /* 设备本地完成检测后直接上报的采样汇总，自动落库并转发 */
    db.upsertSession({
      id: message.id || `dev-${now}`,
      deviceId,
      startedAt: Number(message.started_at) || (now - 3200),
      at: Number(message.at) || now,
      durationMs: Number(message.duration_ms) || 3200,
      source: 'device',
      temp: message.temp_c,
      humi: message.humidity_pct,
      press: message.pressure_hpa,
      rs: message.gas_kohm,
      co2: message.co2_ppm,
      count: message.sample_count || 1,
      heatStable: Boolean(message.heat_stable),
      verdict: message.freshness || message.food_class
        ? {
          foodClass: message.food_class || null,
          freshness: message.freshness || null,
          confidence: message.confidence,
          score: message.score,
          model: message.model || null,
        }
        : null,
    }).catch((err) => console.warn('[relay] upsert device session failed:', err.message));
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
  const remoteIp = req.headers['x-real-ip'] || req.socket.remoteAddress;
  device = {
    ws,
    id,
    fw: null,
    since: Date.now(),
    lastSeen: Date.now(),
    remote: remoteIp,
  };
  console.log(`[relay] device online id=${id} remote=${device.remote}`);
  db.insertDeviceEvent(id, 'online', { remoteIp }).catch(() => {});
  send(ws, { type: 'relay.ready', id, time: nowIso(), viewers: viewers.size, dbReady: db.isReady() });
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
      const oldId = device.id;
      const oldRemote = device.remote;
      console.log('[relay] device offline');
      deviceSince = device.lastSeen;
      device = null;
      lastSensor = null;
      db.insertDeviceEvent(oldId, 'offline', { remoteIp: oldRemote }).catch(() => {});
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
  const remoteIp = req.headers['x-real-ip'] || req.socket.remoteAddress;
  viewers.set(ws, { since: Date.now(), remote: remoteIp });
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

async function start() {
  await db.init();
  server.listen(PORT, HOST, () => {
    console.log(`[relay] listening ${HOST}:${PORT} token=${TOKEN ? 'set' : 'empty'} db=${db.isReady() ? 'mysql' : 'memory'}`);
  });
}

start();

async function shutdown() {
  console.log('[relay] shutting down');
  server.close(async () => {
    await db.close();
    process.exit(0);
  });
}

process.on('SIGTERM', shutdown);
process.on('SIGINT', shutdown);
