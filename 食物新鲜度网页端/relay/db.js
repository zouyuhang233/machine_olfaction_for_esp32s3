'use strict';

const fs = require('fs');
const path = require('path');

let mysql = null;
try {
  mysql = require('mysql2/promise');
} catch {
  mysql = null;
}

const DB_HOST = process.env.MYSQL_HOST || '127.0.0.1';
const DB_PORT = Number(process.env.MYSQL_PORT || 3306);
const DB_USER = process.env.MYSQL_USER || '';
const DB_PASSWORD = process.env.MYSQL_PASSWORD || '';
const DB_NAME = process.env.MYSQL_DATABASE || '';
const RETENTION_DAYS = Math.max(1, Number(process.env.DB_RETENTION_DAYS || 30));

let pool = null;
let ready = false;
let lastError = null;
let pruneTimer = null;

function toNum(v) {
  if (v === null || v === undefined || v === '') return null;
  const n = Number(v);
  return Number.isFinite(n) ? n : null;
}

function toInt(v) {
  const n = toNum(v);
  return n === null ? null : Math.round(n);
}

function toBoolInt(v) {
  return v ? 1 : 0;
}

function sanitizeStr(v, maxLen) {
  if (v === null || v === undefined) return null;
  const s = String(v).trim();
  if (!s) return null;
  return s.slice(0, maxLen);
}

async function init() {
  if (!mysql || !DB_NAME || !DB_USER) {
    console.warn('[db] 未配置 MYSQL_DATABASE / MYSQL_USER 或未安装 mysql2，跳过数据库持久化');
    ready = false;
    return false;
  }

  try {
    pool = mysql.createPool({
      host: DB_HOST,
      port: DB_PORT,
      user: DB_USER,
      password: DB_PASSWORD,
      database: DB_NAME,
      waitForConnections: true,
      connectionLimit: 6,
      queueLimit: 200,
      charset: 'utf8mb4',
      multipleStatements: true,
    });

    await pool.query('SELECT 1');

    const schemaPath = path.join(__dirname, 'schema.sql');
    if (fs.existsSync(schemaPath)) {
      const sql = fs.readFileSync(schemaPath, 'utf8');
      await pool.query(sql);
    }

    ready = true;
    lastError = null;
    console.log(`[db] MySQL connected: ${DB_USER}@${DB_HOST}:${DB_PORT}/${DB_NAME}`);

    pruneOldReadings().catch((err) => console.warn('[db] initial prune failed:', err.message));
    pruneTimer = setInterval(() => {
      pruneOldReadings().catch((err) => console.warn('[db] prune failed:', err.message));
    }, 3600 * 1000);
    if (pruneTimer.unref) pruneTimer.unref();

    return true;
  } catch (err) {
    lastError = err.message;
    ready = false;
    console.error('[db] MySQL init failed:', err.message);
    return false;
  }
}

async function close() {
  if (pruneTimer) {
    clearInterval(pruneTimer);
    pruneTimer = null;
  }
  if (pool) {
    try {
      await pool.end();
    } catch { /* ignore */ }
    pool = null;
  }
  ready = false;
}

function isReady() {
  return ready && Boolean(pool);
}

function status() {
  return {
    ready: isReady(),
    database: DB_NAME || null,
    retentionDays: RETENTION_DAYS,
    error: lastError,
  };
}

async function pruneOldReadings() {
  if (!isReady()) return;
  const cutoff = Date.now() - RETENTION_DAYS * 86400 * 1000;
  const [res] = await pool.execute('DELETE FROM sensor_readings WHERE recorded_at < ? LIMIT 50000', [cutoff]);
  if (res && res.affectedRows > 0) {
    console.log(`[db] pruned ${res.affectedRows} old sensor readings (> ${RETENTION_DAYS}d)`);
  }
}

async function insertReading(deviceId, msg, recordedAt = Date.now()) {
  if (!isReady() || !msg) return;
  try {
    await pool.execute(
      `INSERT INTO sensor_readings (
        device_id, recorded_at, device_ms, sample_seq,
        temp_c, humidity_pct, pressure_hpa, gas_kohm,
        co2_ppm, scd41_temp_c, scd41_humi_pct,
        valid, gas_valid, heat_stable, scd41_present, scd41_valid,
        chip_id, variant_id
      ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
      [
        sanitizeStr(deviceId, 64) || 'Olfaction-ESP32',
        recordedAt,
        toInt(msg.ms),
        toInt(msg.sample),
        toNum(msg.temp_c),
        toNum(msg.humidity_pct),
        toNum(msg.pressure_hpa),
        toNum(msg.gas_kohm),
        toInt(msg.co2_ppm),
        toNum(msg.scd41_temp_c),
        toNum(msg.scd41_humi_pct),
        toBoolInt(msg.valid),
        toBoolInt(msg.gas_valid),
        toBoolInt(msg.heat_stable),
        toBoolInt(msg.scd41_present),
        toBoolInt(msg.scd41_valid),
        toInt(msg.chip_id),
        toInt(msg.variant_id),
      ],
    );
  } catch (err) {
    lastError = err.message;
    console.warn('[db] insertReading failed:', err.message);
  }
}

async function insertDeviceEvent(deviceId, eventType, { fw = null, remoteIp = null, detail = null } = {}) {
  if (!isReady()) return;
  try {
    await pool.execute(
      `INSERT INTO device_events (device_id, event_type, fw, remote_ip, detail, created_at)
       VALUES (?, ?, ?, ?, ?, ?)`,
      [
        sanitizeStr(deviceId, 64) || 'Olfaction-ESP32',
        sanitizeStr(eventType, 32) || 'unknown',
        sanitizeStr(fw, 64),
        sanitizeStr(remoteIp, 64),
        sanitizeStr(detail, 255),
        Date.now(),
      ],
    );
  } catch (err) {
    console.warn('[db] insertDeviceEvent failed:', err.message);
  }
}

function mapReadingRow(row) {
  return {
    id: Number(row.id),
    device_id: row.device_id,
    t: Number(row.recorded_at),
    ms: row.device_ms === null ? 0 : Number(row.device_ms),
    sample: row.sample_seq === null ? 0 : Number(row.sample_seq),
    temp_c: toNum(row.temp_c),
    humidity_pct: toNum(row.humidity_pct),
    pressure_hpa: toNum(row.pressure_hpa),
    gas_kohm: toNum(row.gas_kohm),
    co2_ppm: toInt(row.co2_ppm),
    scd41_temp_c: toNum(row.scd41_temp_c),
    scd41_humi_pct: toNum(row.scd41_humi_pct),
    valid: Boolean(row.valid),
    gas_valid: Boolean(row.gas_valid),
    heat_stable: Boolean(row.heat_stable),
    scd41_present: Boolean(row.scd41_present),
    scd41_valid: Boolean(row.scd41_valid),
    chip_id: toInt(row.chip_id),
    variant_id: toInt(row.variant_id),
  };
}

async function queryReadings({ deviceId = '', minutes = 60, limit = 1800, since = 0 } = {}) {
  if (!isReady()) return { rows: [], total: 0 };

  const safeLimit = Math.max(10, Math.min(5000, Number(limit) || 1800));
  const safeMinutes = Math.max(1, Math.min(43200, Number(minutes) || 60));
  const startTs = since > 0 ? Number(since) : Date.now() - safeMinutes * 60 * 1000;

  const where = ['recorded_at >= ?'];
  const params = [startTs];
  if (deviceId) {
    where.push('device_id = ?');
    params.push(deviceId);
  }
  const whereSql = where.join(' AND ');

  const [[countRow]] = await pool.execute(
    `SELECT COUNT(*) AS cnt FROM sensor_readings WHERE ${whereSql}`,
    params,
  );
  const total = Number(countRow?.cnt || 0);
  if (total === 0) return { rows: [], total: 0 };

  /* 当时间窗内数据点多于 limit 时按等步长抽稀，保留首尾点。 */
  const fetchLimit = Math.min(total, 36000);
  const [rawRows] = await pool.query(
    `SELECT id, device_id, recorded_at, device_ms, sample_seq,
            temp_c, humidity_pct, pressure_hpa, gas_kohm,
            co2_ppm, scd41_temp_c, scd41_humi_pct,
            valid, gas_valid, heat_stable, scd41_present, scd41_valid,
            chip_id, variant_id
     FROM sensor_readings
     WHERE ${whereSql}
     ORDER BY recorded_at ASC
     LIMIT ${fetchLimit}`,
    params,
  );

  let selected = rawRows;
  if (rawRows.length > safeLimit) {
    selected = [];
    const step = (rawRows.length - 1) / (safeLimit - 1);
    for (let i = 0; i < safeLimit; i += 1) {
      selected.push(rawRows[Math.round(i * step)]);
    }
  }

  return {
    rows: selected.map(mapReadingRow),
    total,
  };
}

async function getLatestReading(deviceId = '') {
  if (!isReady()) return null;
  const sql = deviceId
    ? 'SELECT * FROM sensor_readings WHERE device_id = ? ORDER BY recorded_at DESC LIMIT 1'
    : 'SELECT * FROM sensor_readings ORDER BY recorded_at DESC LIMIT 1';
  const [rows] = await pool.execute(sql, deviceId ? [deviceId] : []);
  return rows.length ? mapReadingRow(rows[0]) : null;
}

function mapSessionRow(row) {
  const verdict = row.freshness || row.food_class || row.model
    ? {
      foodClass: row.food_class || null,
      freshness: row.freshness || null,
      confidence: toNum(row.confidence),
      score: toNum(row.score),
      model: row.model || null,
    }
    : null;

  return {
    id: row.id,
    deviceId: row.device_id,
    startedAt: Number(row.started_at),
    at: Number(row.finished_at),
    durationMs: Number(row.duration_ms),
    source: row.source,
    temp: toNum(row.temp_c),
    humi: toNum(row.humidity_pct),
    press: toNum(row.pressure_hpa),
    rs: toNum(row.gas_kohm),
    co2: toInt(row.co2_ppm),
    count: Number(row.sample_count || 0),
    heatStable: Boolean(row.heat_stable),
    verdict,
    note: row.note || null,
    synced: true,
  };
}

async function listSessions({ deviceId = '', limit = 50 } = {}) {
  if (!isReady()) return [];
  const safeLimit = Math.max(1, Math.min(200, Number(limit) || 50));
  const where = deviceId ? 'WHERE device_id = ?' : '';
  const params = deviceId ? [deviceId] : [];
  const [rows] = await pool.query(
    `SELECT * FROM detect_sessions ${where} ORDER BY finished_at DESC LIMIT ${safeLimit}`,
    params,
  );
  return rows.map(mapSessionRow);
}

async function upsertSession(payload) {
  if (!isReady() || !payload) return null;
  const now = Date.now();
  const id = sanitizeStr(payload.id, 64) || `s-${now}`;
  const deviceId = sanitizeStr(payload.deviceId || payload.device_id, 64) || 'Olfaction-ESP32';
  const startedAt = Number(payload.startedAt || payload.started_at || payload.at || now);
  const finishedAt = Number(payload.at || payload.finishedAt || payload.finished_at || now);
  const durationMs = Math.max(0, Number(payload.durationMs || payload.duration_ms || 3200));
  const source = sanitizeStr(payload.source, 16) || 'live';
  const verdict = payload.verdict && typeof payload.verdict === 'object' ? payload.verdict : {};

  await pool.execute(
    `INSERT INTO detect_sessions (
      id, device_id, started_at, finished_at, duration_ms, source,
      temp_c, humidity_pct, pressure_hpa, gas_kohm, co2_ppm,
      sample_count, heat_stable,
      food_class, freshness, confidence, score, model, note
    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    ON DUPLICATE KEY UPDATE
      finished_at = VALUES(finished_at),
      temp_c = COALESCE(VALUES(temp_c), temp_c),
      humidity_pct = COALESCE(VALUES(humidity_pct), humidity_pct),
      pressure_hpa = COALESCE(VALUES(pressure_hpa), pressure_hpa),
      gas_kohm = COALESCE(VALUES(gas_kohm), gas_kohm),
      co2_ppm = COALESCE(VALUES(co2_ppm), co2_ppm),
      sample_count = GREATEST(sample_count, VALUES(sample_count)),
      heat_stable = VALUES(heat_stable),
      food_class = COALESCE(VALUES(food_class), food_class),
      freshness = COALESCE(VALUES(freshness), freshness),
      confidence = COALESCE(VALUES(confidence), confidence),
      score = COALESCE(VALUES(score), score),
      model = COALESCE(VALUES(model), model),
      note = COALESCE(VALUES(note), note)`,
    [
      id,
      deviceId,
      startedAt,
      finishedAt,
      durationMs,
      source,
      toNum(payload.temp ?? payload.temp_c),
      toNum(payload.humi ?? payload.humidity_pct),
      toNum(payload.press ?? payload.pressure_hpa),
      toNum(payload.rs ?? payload.gas_kohm),
      toInt(payload.co2 ?? payload.co2_ppm),
      Math.max(0, toInt(payload.count ?? payload.sample_count) || 0),
      toBoolInt(payload.heatStable ?? payload.heat_stable),
      sanitizeStr(verdict.foodClass ?? verdict.food_class ?? payload.food_class, 32),
      sanitizeStr(verdict.freshness ?? payload.freshness, 32),
      toNum(verdict.confidence ?? payload.confidence),
      toNum(verdict.score ?? payload.score),
      sanitizeStr(verdict.model ?? payload.model, 64),
      sanitizeStr(payload.note, 255),
    ],
  );

  const [rows] = await pool.execute('SELECT * FROM detect_sessions WHERE id = ? LIMIT 1', [id]);
  return rows.length ? mapSessionRow(rows[0]) : null;
}

async function deleteSession(id) {
  if (!isReady() || !id) return false;
  const [res] = await pool.execute('DELETE FROM detect_sessions WHERE id = ?', [id]);
  return Boolean(res && res.affectedRows > 0);
}

async function clearSessions(deviceId = '') {
  if (!isReady()) return 0;
  const [res] = deviceId
    ? await pool.execute('DELETE FROM detect_sessions WHERE device_id = ?', [deviceId])
    : await pool.execute('DELETE FROM detect_sessions');
  return Number(res?.affectedRows || 0);
}

async function getStats() {
  if (!isReady()) {
    return { ready: false, readings: 0, sessions: 0, lastReadingAt: null };
  }
  try {
    const [[r]] = await pool.query('SELECT COUNT(*) AS cnt, MAX(recorded_at) AS last_at FROM sensor_readings');
    const [[s]] = await pool.query('SELECT COUNT(*) AS cnt FROM detect_sessions');
    return {
      ready: true,
      readings: Number(r?.cnt || 0),
      sessions: Number(s?.cnt || 0),
      lastReadingAt: r?.last_at ? Number(r.last_at) : null,
    };
  } catch (err) {
    lastError = err.message;
    return { ready: false, readings: 0, sessions: 0, lastReadingAt: null, error: err.message };
  }
}

module.exports = {
  init,
  close,
  isReady,
  status,
  insertReading,
  insertDeviceEvent,
  queryReadings,
  getLatestReading,
  listSessions,
  upsertSession,
  deleteSession,
  clearSessions,
  getStats,
};
