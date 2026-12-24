import { Router } from 'express';
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { q, q1, withTx } from '../db.js';
import { requireToken } from '../auth.js';
import {
  assignPhaseByTime, computeFeatures, normalizeFrames,
} from '../features.js';
import {
  badRequest, buildBatchCode, buildSampleCode, clampStr, conflict, csvCell, ENV_DOMAINS,
  EDIBILITY, FOOD_CATEGORIES, FRESHNESS_LEVELS, jsonOrNull, notFound, nowMs, oneOf,
  parseCsv, parseJson, QC_STATUS, SPLITS, toInt, toNum, wrap,
} from '../util.js';

const router = Router();

const __samplesDir = path.dirname(fileURLToPath(import.meta.url));
const SAMPLE_PHOTOS_DIR = path.resolve(__samplesDir, '..', '..', 'uploads', 'samples');
const SAMPLE_CSV_DIR = path.resolve(__samplesDir, '..', '..', 'uploads', 'csv');
const PHOTO_MIME_EXT = {
  'image/jpeg': '.jpg',
  'image/jpg': '.jpg',
  'image/png': '.png',
  'image/webp': '.webp',
  'image/gif': '.gif',
};
const MAX_PHOTO_BYTES = 10 * 1024 * 1024; // 单张照片上限 10MB
const MAX_PHOTOS_PER_SAMPLE = 20;
const MAX_CSV_BYTES = 16 * 1024 * 1024; // 单个 CSV 上限 16MB
const MAX_CSV_PER_SAMPLE = 10;

function extractExtraObj(raw) {
  const parsed = parseJson(raw);
  return parsed && typeof parsed === 'object' && !Array.isArray(parsed) ? { ...parsed } : {};
}

function listPhotosFromExtra(raw) {
  const extra = extractExtraObj(raw);
  return Array.isArray(extra.photos) ? extra.photos : [];
}

function listCsvFromExtra(raw) {
  const extra = extractExtraObj(raw);
  return Array.isArray(extra.csv_files) ? extra.csv_files : [];
}

function safeUnlinkPhoto(filename) {
  if (!filename || typeof filename !== 'string') return;
  const base = path.basename(filename);
  if (base !== filename || !base.startsWith('sample_')) return;
  try {
    fs.unlinkSync(path.join(SAMPLE_PHOTOS_DIR, base));
  } catch {
    /* ignore missing file */
  }
}

function safeUnlinkCsv(filename) {
  if (!filename || typeof filename !== 'string') return;
  const base = path.basename(filename);
  if (base !== filename || !base.startsWith('sample_')) return;
  try {
    fs.unlinkSync(path.join(SAMPLE_CSV_DIR, base));
  } catch {
    /* ignore missing file */
  }
}

function sanitizeDownloadName(name, fallback) {
  const cleaned = String(name || '')
    .replace(/[\\/:*?"<>|\r\n]+/g, '_')
    .trim()
    .slice(0, 120);
  if (!cleaned) return fallback;
  return cleaned.toLowerCase().endsWith('.csv') ? cleaned : `${cleaned}.csv`;
}

function countCsvDataRows(buf) {
  const text = buf.toString('utf8').replace(/^\uFEFF/, '');
  const lines = text.split(/\r?\n/).filter((line) => line.trim().length > 0);
  return Math.max(0, lines.length - 1);
}

function buildCsvFromFrames(sample, frames) {
  const stepTemps = [];
  const tempSet = new Set();
  for (const f of frames) {
    const steps = Array.isArray(f.tm_steps) ? f.tm_steps : [];
    for (const st of steps) {
      const t = Number(st?.t);
      if (Number.isFinite(t) && t > 0 && !tempSet.has(t)) {
        tempSet.add(t);
        stepTemps.push(t);
      }
    }
  }
  stepTemps.sort((a, b) => a - b);

  const headers = [
    'seq_idx',
    'rel_ms',
    'phase',
    'heater_profile',
    'gas_kohm',
    'co2_ppm',
    'temp_c',
    'humidity_pct',
    'pressure_hpa',
    'scd41_temp_c',
    'scd41_humi_pct',
    'nh3_kohm',
    'heat_stable',
    ...stepTemps.map((t) => `tm_${t}c_kohm`),
  ];

  const rows = [headers.join(',')];
  for (const f of frames) {
    const steps = Array.isArray(f.tm_steps) ? f.tm_steps : [];
    const byTemp = new Map();
    for (const st of steps) {
      const t = Number(st?.t);
      if (Number.isFinite(t) && st?.ok !== 0 && st?.rs !== null && st?.rs !== undefined) {
        byTemp.set(t, st.rs);
      }
    }
    const cols = [
      csvCell(f.seq_idx),
      csvCell(f.rel_ms),
      csvCell(f.phase),
      csvCell(sample.heater_profile),
      csvCell(f.gas_kohm),
      csvCell(f.co2_ppm),
      csvCell(f.temp_c),
      csvCell(f.humidity_pct),
      csvCell(f.pressure_hpa),
      csvCell(f.scd41_temp_c),
      csvCell(f.scd41_humi_pct),
      csvCell(f.nh3_kohm),
      csvCell(f.heat_stable ? 1 : 0),
      ...stepTemps.map((t) => csvCell(byTemp.has(t) ? byTemp.get(t) : '')),
    ];
    rows.push(cols.join(','));
  }
  return `\uFEFF${rows.join('\r\n')}\r\n`;
}

const SAMPLE_COLS = `
  s.id, s.sample_code, s.batch_id, s.source_client, s.device_id, s.fw_version,
  s.freshness_level, s.edibility, s.storage_hours, s.sensory_score,
  s.qc_status, s.qc_reason, s.heater_profile, s.fan_pwm,
  s.started_at, s.ended_at, s.frame_count,
  s.r0_gas_kohm, s.gas_kohm_mean, s.gas_kohm_min, s.gas_kohm_max, s.gas_kohm_std,
  s.gas_ratio_min, s.gas_slope, s.co2_ppm_mean, s.co2_ppm_max, s.co2_slope,
  s.temp_c_mean, s.humidity_pct_mean, s.pressure_hpa_mean, s.abs_humidity_gm3,
  s.heat_stable_ratio, s.note, s.created_at,
  s.extra_features_json, s.tags_json,
  b.batch_code, b.food_category, b.food_sub_code, b.food_sub_name, b.env_domain,
  b.storage_temp_target_c, b.origin_note AS batch_origin_note, b.dataset_split
`;

/** 事务内创建批次（上传 / 导入时自动建） */
async function createBatchInTx(conn, data) {
  const category = oneOf(data.food_category, FOOD_CATEGORIES, 'batch.food_category', { required: true });
  const code = clampStr(data.batch_code, 64) || buildBatchCode({ foodCategory: category, foodSubCode: data.food_sub_code });
  // 事务内统一走同一个连接：避免在事务里借池连接（可能等待同一事务持有的锁）
  const [dups] = await conn.query('SELECT id FROM ds_batches WHERE batch_code = ?', [code]);
  if (dups.length) throw conflict(`批次编码已存在：${code}`, { id: dups[0].id, batch_code: code });
  const [r] = await conn.query(
    `INSERT INTO ds_batches
      (batch_code, food_category, food_sub_code, food_sub_name, env_domain, storage_temp_target_c,
       weight_g, container_type, dataset_split, origin_note, created_at)
     VALUES (?,?,?,?,?,?,?,?,?,?,?)`,
    [
      code, category, clampStr(data.food_sub_code, 32), clampStr(data.food_sub_name, 64),
      oneOf(data.env_domain, ENV_DOMAINS, 'batch.env_domain') || 'fridge_4c',
      toNum(data.storage_temp_target_c), toNum(data.weight_g), clampStr(data.container_type, 32),
      oneOf(data.dataset_split, SPLITS, 'batch.dataset_split') || 'unassigned',
      clampStr(data.origin_note, 255), nowMs(),
    ],
  );
  return { id: r.insertId, batch_code: code, created: true };
}

/** 解析 batch 归属：batch_id / batch 对象 / 已存在的 batch_code（全部在事务连接内查询） */
async function resolveBatch(conn, body) {
  const batchId = toInt(body.batch_id, null, { min: 1 });
  if (batchId) {
    const [rows] = await conn.query(
      'SELECT id, batch_code, food_category FROM ds_batches WHERE id = ?',
      [batchId],
    );
    if (!rows.length) throw badRequest(`batch_id=${batchId} 不存在`);
    return { id: rows[0].id, batch_code: rows[0].batch_code, created: false };
  }
  if (body.batch && typeof body.batch === 'object') {
    return createBatchInTx(conn, body.batch);
  }
  const code = clampStr(body.batch_code, 64);
  if (code) {
    const [rows] = await conn.query(
      'SELECT id, batch_code, food_category FROM ds_batches WHERE batch_code = ?',
      [code],
    );
    if (!rows.length) throw badRequest(`batch_code=${code} 不存在（可改传 batch 对象自动创建）`);
    return { id: rows[0].id, batch_code: rows[0].batch_code, created: false };
  }
  throw badRequest('必须提供 batch_id、batch_code 或 batch 对象之一');
}

/** 批量写入帧（分块，避免单条 SQL 过大） */
async function insertFrames(conn, sampleId, frames, chunkSize = 500) {
  const cols = [
    'sample_id', 'seq_idx', 'rel_ms', 'phase', 'temp_c', 'humidity_pct', 'pressure_hpa',
    'gas_kohm', 'co2_ppm', 'scd41_temp_c', 'scd41_humi_pct', 'nh3_kohm', 'heat_stable', 'tm_steps_json',
  ];
  const rows = frames.map((f) => [
    sampleId, f.seq_idx, f.rel_ms, f.phase, f.temp_c, f.humidity_pct, f.pressure_hpa,
    f.gas_kohm, f.co2_ppm, f.scd41_temp_c, f.scd41_humi_pct, f.nh3_kohm, f.heat_stable,
    jsonOrNull(f.tm_steps),
  ]);
  for (let i = 0; i < rows.length; i += chunkSize) {
    const slice = rows.slice(i, i + chunkSize);
    const placeholders = slice.map(() => `(${cols.map(() => '?').join(',')})`).join(',');
    await conn.query(
      `INSERT INTO ds_sample_frames (${cols.join(',')}) VALUES ${placeholders}`,
      slice.flat(),
    );
  }
}

/** 把标签字段抽出来，供 upload / import 复用 */
function labelFields(body) {
  return {
    source_client: clampStr(body.source_client, 32) || 'qt-host',
    device_id: clampStr(body.device_id, 64),
    fw_version: clampStr(body.fw_version, 64),
    freshness_level: oneOf(body.freshness_level, FRESHNESS_LEVELS, 'freshness_level') || 'na',
    edibility: oneOf(body.edibility, EDIBILITY, 'edibility') || 'na',
    storage_hours: toNum(body.storage_hours),
    sensory_score: toInt(body.sensory_score, null, { min: 1, max: 5 }),
    heater_profile: clampStr(body.heater_profile, 64) || 'fixed_300c_100ms',
    fan_pwm: toInt(body.fan_pwm, 50, { min: 0, max: 255 }),
    note: clampStr(body.note, 4000),
    qc_status: oneOf(body.qc_status, QC_STATUS, 'qc_status') || 'pending',
    extra_features_json: jsonOrNull(body.extra_features_json ?? body.extra_features),
    tags_json: jsonOrNull(body.tags_json ?? body.tags),
  };
}

/** 上传 / 导入共用落库逻辑（批次解析、样本编码与写入都在同一事务内） */
async function persistSample(body, frames, batchRef, sourceClient) {
  if (!frames.length) throw badRequest('frames 为空，无法创建样本');
  const labels = labelFields({ ...body, source_client: body.source_client || sourceClient });
  const lastRel = frames.reduce((m, f) => Math.max(m, f.rel_ms), 0);
  const endedAt = toNum(body.ended_at, null) ?? nowMs();
  const startedAt = toNum(body.started_at, null) ?? Math.max(0, endedAt - lastRel);
  // 单帧样本允许 started_at == ended_at，只拒绝时间倒流
  if (startedAt > endedAt) throw badRequest('started_at 不能晚于 ended_at');

  const features = computeFeatures(frames);
  let extraFeaturesJson = labels.extra_features_json;
  if (features.tm_summary) {
    const mergedExtra = extractExtraObj(extraFeaturesJson);
    mergedExtra.tm = features.tm_summary;
    extraFeaturesJson = jsonOrNull(mergedExtra);
  }

  const result = await withTx(async (conn) => {
    // 1) 解析批次（必须拿到 batch_code 才能生成可读样本编码）
    let batch;
    if (batchRef && batchRef.id) {
      const [rows] = await conn.query('SELECT id, batch_code FROM ds_batches WHERE id = ?', [batchRef.id]);
      if (!rows.length) throw badRequest(`batch_id=${batchRef.id} 不存在`);
      batch = { id: rows[0].id, batch_code: rows[0].batch_code, created: false };
    } else {
      batch = await resolveBatch(conn, body);
    }

    // 2) 生成唯一样本编码
    const sampleCode = clampStr(body.sample_code, 64) || buildSampleCode(batch.batch_code);
    const [dup] = await conn.query('SELECT id FROM ds_samples WHERE sample_code = ?', [sampleCode]);
    if (dup.length) throw conflict(`样本编码已存在：${sampleCode}`, { sample_code: sampleCode, id: dup[0].id });

    const [ins] = await conn.query(
      `INSERT INTO ds_samples
        (sample_code, batch_id, source_client, device_id, fw_version, freshness_level, edibility,
         storage_hours, sensory_score, qc_status, qc_reason, heater_profile, fan_pwm,
         started_at, ended_at, frame_count,
         r0_gas_kohm, gas_kohm_mean, gas_kohm_min, gas_kohm_max, gas_kohm_std, gas_ratio_min, gas_slope,
         co2_ppm_mean, co2_ppm_max, co2_slope, temp_c_mean, humidity_pct_mean, pressure_hpa_mean,
         abs_humidity_gm3, heat_stable_ratio, extra_features_json, tags_json, note, created_at)
       VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)`,
      [
        sampleCode, batch.id, labels.source_client, labels.device_id, labels.fw_version,
        labels.freshness_level, labels.edibility, labels.storage_hours, labels.sensory_score,
        labels.qc_status, clampStr(body.qc_reason, 255), labels.heater_profile, labels.fan_pwm,
        Math.round(startedAt), Math.round(endedAt), features.frame_count,
        features.r0_gas_kohm, features.gas_kohm_mean, features.gas_kohm_min, features.gas_kohm_max,
        features.gas_kohm_std, features.gas_ratio_min, features.gas_slope,
        features.co2_ppm_mean, features.co2_ppm_max, features.co2_slope,
        features.temp_c_mean, features.humidity_pct_mean, features.pressure_hpa_mean,
        features.abs_humidity_gm3, features.heat_stable_ratio,
        extraFeaturesJson, labels.tags_json, labels.note, nowMs(),
      ],
    );
    await insertFrames(conn, ins.insertId, frames);
    return { id: ins.insertId, batch, sampleCode };
  });

  return {
    sample_id: result.id,
    sample_code: result.sampleCode,
    batch_id: result.batch.id,
    batch_code: result.batch.batch_code,
    batch_created: Boolean(result.batch.created),
    frame_count: features.frame_count,
    features,
  };
}

/** GET /api/samples —— 多维筛选 + 分页 */
router.get('/samples', wrap(async (req, res) => {
  const where = [];
  const params = [];
  const category = oneOf(req.query.category, FOOD_CATEGORIES, 'category');
  const split = oneOf(req.query.split, SPLITS, 'split');
  const domain = oneOf(req.query.env_domain, ENV_DOMAINS, 'env_domain');
  const qc = oneOf(req.query.qc_status, QC_STATUS, 'qc_status');
  const freshness = oneOf(req.query.freshness_level, FRESHNESS_LEVELS, 'freshness_level');
  const edibility = oneOf(req.query.edibility, EDIBILITY, 'edibility');
  const batchId = toInt(req.query.batch_id, null, { min: 1 });
  const deviceId = clampStr(req.query.device_id, 64);
  const sourceClient = clampStr(req.query.source_client, 32);
  const from = toNum(req.query.from, null);
  const to = toNum(req.query.to, null);
  const kw = clampStr(req.query.q, 64);

  if (category) { where.push('b.food_category = ?'); params.push(category); }
  if (split) { where.push('b.dataset_split = ?'); params.push(split); }
  if (domain) { where.push('b.env_domain = ?'); params.push(domain); }
  if (qc) { where.push('s.qc_status = ?'); params.push(qc); }
  if (freshness) { where.push('s.freshness_level = ?'); params.push(freshness); }
  if (edibility) { where.push('s.edibility = ?'); params.push(edibility); }
  if (batchId) { where.push('s.batch_id = ?'); params.push(batchId); }
  if (deviceId) { where.push('s.device_id = ?'); params.push(deviceId); }
  if (sourceClient) { where.push('s.source_client = ?'); params.push(sourceClient); }
  if (from !== null) { where.push('s.started_at >= ?'); params.push(Math.round(from)); }
  if (to !== null) { where.push('s.started_at <= ?'); params.push(Math.round(to)); }
  if (kw) {
    where.push('(s.sample_code LIKE ? OR b.batch_code LIKE ? OR b.food_sub_name LIKE ? OR s.note LIKE ?)');
    const like = `%${kw}%`;
    params.push(like, like, like, like);
  }
  const whereSql = where.length ? `WHERE ${where.join(' AND ')}` : '';
  const page = toInt(req.query.page, 1, { min: 1 });
  const pageSize = toInt(req.query.pageSize, 20, { min: 1, max: 200 });
  const sort = String(req.query.sort || 'id_desc');

  const orderBy = {
    id_desc: 's.id DESC',
    id_asc: 's.id ASC',
    started_desc: 's.started_at DESC',
    started_asc: 's.started_at ASC',
    gas_desc: 's.gas_kohm_mean DESC',
    gas_asc: 's.gas_kohm_mean ASC',
    ratio_asc: 'COALESCE(s.gas_ratio_min, 999) ASC, s.id DESC',
    ratio_desc: 'COALESCE(s.gas_ratio_min, -1) DESC, s.id DESC',
  }[sort] || 's.id DESC';

  const totalRow = await q1(
    `SELECT COUNT(*) AS n FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id ${whereSql}`,
    params,
  );
  const items = await q(
    `SELECT ${SAMPLE_COLS}
     FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
     ${whereSql} ORDER BY ${orderBy} LIMIT ? OFFSET ?`,
    [...params, pageSize, (page - 1) * pageSize],
  );
  res.json({
    ok: true,
    page,
    pageSize,
    total: totalRow?.n ?? 0,
    totalPages: Math.max(1, Math.ceil((totalRow?.n ?? 0) / pageSize)),
    items,
  });
}));

/** GET /api/samples/:id —— 详情（含完整时序帧） */
router.get('/samples/:id', wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  if (!id) throw badRequest('样本 id 非法');
  const sample = await q1(
    `SELECT ${SAMPLE_COLS} FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id WHERE s.id = ?`,
    [id],
  );
  if (!sample) throw notFound('样本不存在');
  const frames = await q(
    `SELECT seq_idx, rel_ms, phase, temp_c, humidity_pct, pressure_hpa, gas_kohm, co2_ppm,
            scd41_temp_c, scd41_humi_pct, nh3_kohm, heat_stable, tm_steps_json
     FROM ds_sample_frames WHERE sample_id = ? ORDER BY seq_idx ASC`,
    [id],
  );
  res.json({
    ok: true,
    item: { ...sample, extra_features: parseJson(sample.extra_features_json), tags: parseJson(sample.tags_json) },
    frames: frames.map((f) => ({ ...f, tm_steps: parseJson(f.tm_steps_json) })),
    frameCount: frames.length,
  });
}));

/** PATCH /api/samples/:id —— 更新标签 / 质检状态 */
router.patch('/samples/:id', requireToken, wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  if (!id) throw badRequest('样本 id 非法');
  const exists = await q1('SELECT id FROM ds_samples WHERE id = ?', [id]);
  if (!exists) throw notFound('样本不存在');

  const body = req.body || {};
  const sets = [];
  const params = [];
  const push = (col, val) => { sets.push(`${col} = ?`); params.push(val); };

  if (body.freshness_level !== undefined) push('freshness_level', oneOf(body.freshness_level, FRESHNESS_LEVELS, 'freshness_level', { required: true }));
  if (body.edibility !== undefined) push('edibility', oneOf(body.edibility, EDIBILITY, 'edibility', { required: true }));
  if (body.qc_status !== undefined) push('qc_status', oneOf(body.qc_status, QC_STATUS, 'qc_status', { required: true }));
  if (body.qc_reason !== undefined) push('qc_reason', clampStr(body.qc_reason, 255));
  if (body.storage_hours !== undefined) push('storage_hours', toNum(body.storage_hours));
  if (body.sensory_score !== undefined) push('sensory_score', toInt(body.sensory_score, null, { min: 1, max: 5 }));
  if (body.note !== undefined) push('note', clampStr(body.note, 4000));
  if (body.tags_json !== undefined || body.tags !== undefined) push('tags_json', jsonOrNull(body.tags_json ?? body.tags));
  if (body.extra_features_json !== undefined || body.extra_features !== undefined) {
    push('extra_features_json', jsonOrNull(body.extra_features_json ?? body.extra_features));
  }
  if (body.source_client !== undefined) push('source_client', clampStr(body.source_client, 32));
  if (body.device_id !== undefined) push('device_id', clampStr(body.device_id, 64));
  if (body.batch_id !== undefined) {
    const bid = toInt(body.batch_id, null, { min: 1 });
    const b = await q1('SELECT id FROM ds_batches WHERE id = ?', [bid]);
    if (!b) throw badRequest(`batch_id=${bid} 不存在`);
    push('batch_id', bid);
  }
  if (!sets.length) throw badRequest('没有可更新的字段');
  params.push(id);
  await q(`UPDATE ds_samples SET ${sets.join(', ')} WHERE id = ?`, params);
  const item = await q1(
    `SELECT ${SAMPLE_COLS} FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id WHERE s.id = ?`,
    [id],
  );
  res.json({ ok: true, item });
}));

/** DELETE /api/samples/:id —— 删除样本（帧随外键级联，并清理关联照片文件） */
router.delete('/samples/:id', requireToken, wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  if (!id) throw badRequest('样本 id 非法');
  const row = await q1('SELECT id, sample_code, frame_count, extra_features_json FROM ds_samples WHERE id = ?', [id]);
  if (!row) throw notFound('样本不存在');
  const photos = listPhotosFromExtra(row.extra_features_json);
  const csvFiles = listCsvFromExtra(row.extra_features_json);
  await q('DELETE FROM ds_samples WHERE id = ?', [id]);
  for (const ph of photos) safeUnlinkPhoto(ph?.filename);
  for (const cf of csvFiles) safeUnlinkCsv(cf?.filename);
  res.json({ ok: true, deleted: { id: row.id, sample_code: row.sample_code, frame_count: row.frame_count } });
}));

/**
 * POST /api/samples/:id/photos —— 上传测试实拍照片（JSON base64 / data URL）
 * body: { data_base64 / data_url, mime?, filename?, caption? }
 */
router.post('/samples/:id/photos', requireToken, wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  if (!id) throw badRequest('样本 id 非法');
  const row = await q1('SELECT id, sample_code, extra_features_json FROM ds_samples WHERE id = ?', [id]);
  if (!row) throw notFound('样本不存在');

  const body = req.body || {};
  let rawData = String(body.data_url || body.data_base64 || body.data || '').trim();
  let mime = String(body.mime || '').trim().toLowerCase();

  const dataUrlMatch = rawData.match(/^data:([^;]+);base64,(.+)$/s);
  if (dataUrlMatch) {
    if (!mime) mime = dataUrlMatch[1].trim().toLowerCase();
    rawData = dataUrlMatch[2];
  }
  if (!rawData) throw badRequest('缺少图片数据（data_base64 或 data_url）');

  const origName = clampStr(body.filename, 128) || '';
  if (!mime) {
    const extLower = path.extname(origName).toLowerCase();
    if (extLower === '.png') mime = 'image/png';
    else if (extLower === '.webp') mime = 'image/webp';
    else if (extLower === '.gif') mime = 'image/gif';
    else mime = 'image/jpeg';
  }
  const ext = PHOTO_MIME_EXT[mime];
  if (!ext) throw badRequest(`不支持的图片格式：${mime}（仅支持 JPG/PNG/WebP/GIF）`);

  const buf = Buffer.from(rawData.replace(/\s+/g, ''), 'base64');
  if (!buf.length) throw badRequest('图片内容为空');
  if (buf.length > MAX_PHOTO_BYTES) throw badRequest('单张图片不能超过 10MB');

  const extra = extractExtraObj(row.extra_features_json);
  const photos = Array.isArray(extra.photos) ? extra.photos.slice() : [];
  if (photos.length >= MAX_PHOTOS_PER_SAMPLE) {
    throw badRequest(`单个样本最多上传 ${MAX_PHOTOS_PER_SAMPLE} 张照片`);
  }

  fs.mkdirSync(SAMPLE_PHOTOS_DIR, { recursive: true });
  const photoId = crypto.randomBytes(6).toString('hex');
  const storedName = `sample_${id}_${nowMs()}_${photoId}${ext}`;
  fs.writeFileSync(path.join(SAMPLE_PHOTOS_DIR, storedName), buf);

  const photo = {
    id: photoId,
    filename: storedName,
    orig_name: origName || storedName,
    url: `/olfaction/api/uploads/samples/${storedName}`,
    mime,
    size: buf.length,
    caption: clampStr(body.caption, 120) || null,
    uploaded_at: nowMs(),
  };
  photos.push(photo);
  extra.photos = photos;

  await q('UPDATE ds_samples SET extra_features_json = ? WHERE id = ?', [JSON.stringify(extra), id]);
  res.status(201).json({ ok: true, photo, photos });
}));

/** DELETE /api/samples/:id/photos/:photoId —— 删除单张实测照片 */
router.delete('/samples/:id/photos/:photoId', requireToken, wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  const photoId = clampStr(req.params.photoId, 64);
  if (!id || !photoId) throw badRequest('参数非法');

  const row = await q1('SELECT id, extra_features_json FROM ds_samples WHERE id = ?', [id]);
  if (!row) throw notFound('样本不存在');

  const extra = extractExtraObj(row.extra_features_json);
  const photos = Array.isArray(extra.photos) ? extra.photos : [];
  const target = photos.find((p) => p && p.id === photoId);
  if (!target) throw notFound('照片不存在');

  const nextPhotos = photos.filter((p) => p && p.id !== photoId);
  extra.photos = nextPhotos;
  await q('UPDATE ds_samples SET extra_features_json = ? WHERE id = ?', [JSON.stringify(extra), id]);
  safeUnlinkPhoto(target.filename);

  res.json({ ok: true, deleted: target, photos: nextPhotos });
}));

/**
 * POST /api/samples/:id/csv —— 上传原始 CSV 记录文件（JSON base64 或纯文本）
 * body: { filename?, data_base64?, data_text?, rows? }
 */
router.post('/samples/:id/csv', requireToken, wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  if (!id) throw badRequest('样本 id 非法');
  const row = await q1('SELECT id, sample_code, extra_features_json FROM ds_samples WHERE id = ?', [id]);
  if (!row) throw notFound('样本不存在');

  const body = req.body || {};
  let buf = null;
  if (typeof body.data_base64 === 'string' && body.data_base64.trim()) {
    buf = Buffer.from(body.data_base64.replace(/\s+/g, ''), 'base64');
  } else if (typeof body.data_text === 'string' && body.data_text.length > 0) {
    buf = Buffer.from(body.data_text, 'utf8');
  } else {
    throw badRequest('缺少 CSV 数据（data_base64 或 data_text）');
  }

  if (!buf.length) throw badRequest('CSV 文件为空');
  if (buf.length > MAX_CSV_BYTES) throw badRequest('单个 CSV 文件不能超过 16MB');

  // 保证落盘文件带 UTF-8 BOM，下载后用 Excel 打开不乱码
  if (!(buf.length >= 3 && buf[0] === 0xEF && buf[1] === 0xBB && buf[2] === 0xBF)) {
    buf = Buffer.concat([Buffer.from([0xEF, 0xBB, 0xBF]), buf]);
  }

  const extra = extractExtraObj(row.extra_features_json);
  const csvFiles = Array.isArray(extra.csv_files) ? extra.csv_files.slice() : [];
  if (csvFiles.length >= MAX_CSV_PER_SAMPLE) {
    throw badRequest(`单个样本最多上传 ${MAX_CSV_PER_SAMPLE} 份 CSV 文件`);
  }

  const origName = sanitizeDownloadName(body.filename, `${row.sample_code}.csv`);
  fs.mkdirSync(SAMPLE_CSV_DIR, { recursive: true });
  const fileId = crypto.randomBytes(6).toString('hex');
  const storedName = `sample_${id}_${nowMs()}_${fileId}.csv`;
  fs.writeFileSync(path.join(SAMPLE_CSV_DIR, storedName), buf);

  const rowCount = toInt(body.rows, null, { min: 0 }) ?? countCsvDataRows(buf);
  const csvMeta = {
    id: fileId,
    filename: storedName,
    orig_name: origName,
    url: `/olfaction/api/uploads/csv/${storedName}`,
    download_url: `/olfaction/api/samples/${id}/csv/download?file_id=${fileId}`,
    size: buf.length,
    rows: rowCount,
    uploaded_at: nowMs(),
  };
  csvFiles.push(csvMeta);
  extra.csv_files = csvFiles;

  await q('UPDATE ds_samples SET extra_features_json = ? WHERE id = ?', [JSON.stringify(extra), id]);
  res.status(201).json({ ok: true, csv: csvMeta, csv_files: csvFiles });
}));

/**
 * GET /api/samples/:id/csv/download —— 下载原始 CSV（若无原始附件则由帧序列即时生成）
 */
router.get('/samples/:id/csv/download', wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  if (!id) throw badRequest('样本 id 非法');
  const sample = await q1(
    `SELECT id, sample_code, heater_profile, extra_features_json FROM ds_samples WHERE id = ?`,
    [id],
  );
  if (!sample) throw notFound('样本不存在');

  const csvFiles = listCsvFromExtra(sample.extra_features_json);
  const requestedId = clampStr(req.query.file_id, 64);
  const target = requestedId
    ? csvFiles.find((f) => f && f.id === requestedId)
    : (csvFiles.length ? csvFiles[csvFiles.length - 1] : null);

  if (target && target.filename) {
    const base = path.basename(target.filename);
    const fullPath = path.join(SAMPLE_CSV_DIR, base);
    if (base === target.filename && base.startsWith('sample_') && fs.existsSync(fullPath)) {
      const dlName = sanitizeDownloadName(target.orig_name, `${sample.sample_code}.csv`);
      res.setHeader('Content-Type', 'text/csv; charset=utf-8');
      res.setHeader('Content-Disposition', `attachment; filename*=UTF-8''${encodeURIComponent(dlName)}`);
      res.sendFile(fullPath);
      return;
    }
  }

  // 回退：老样本没有原始附件时，直接从 ds_sample_frames 动态生成 UTF-8 BOM CSV
  const frames = await q(
    `SELECT seq_idx, rel_ms, phase, temp_c, humidity_pct, pressure_hpa, gas_kohm, co2_ppm,
            scd41_temp_c, scd41_humi_pct, nh3_kohm, heat_stable, tm_steps_json
     FROM ds_sample_frames WHERE sample_id = ? ORDER BY seq_idx ASC`,
    [id],
  );
  const parsedFrames = frames.map((f) => ({ ...f, tm_steps: parseJson(f.tm_steps_json) }));
  const csvContent = buildCsvFromFrames(sample, parsedFrames);
  const dlName = sanitizeDownloadName(`${sample.sample_code}.csv`, `sample_${id}.csv`);
  res.setHeader('Content-Type', 'text/csv; charset=utf-8');
  res.setHeader('Content-Disposition', `attachment; filename*=UTF-8''${encodeURIComponent(dlName)}`);
  res.send(csvContent);
}));

/** DELETE /api/samples/:id/csv/:fileId —— 删除单份原始 CSV 附件 */
router.delete('/samples/:id/csv/:fileId', requireToken, wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  const fileId = clampStr(req.params.fileId, 64);
  if (!id || !fileId) throw badRequest('参数非法');

  const row = await q1('SELECT id, extra_features_json FROM ds_samples WHERE id = ?', [id]);
  if (!row) throw notFound('样本不存在');

  const extra = extractExtraObj(row.extra_features_json);
  const csvFiles = Array.isArray(extra.csv_files) ? extra.csv_files : [];
  const target = csvFiles.find((f) => f && f.id === fileId);
  if (!target) throw notFound('CSV 文件不存在');

  const nextFiles = csvFiles.filter((f) => f && f.id !== fileId);
  extra.csv_files = nextFiles;
  await q('UPDATE ds_samples SET extra_features_json = ? WHERE id = ?', [JSON.stringify(extra), id]);
  safeUnlinkCsv(target.filename);

  res.json({ ok: true, deleted: target, csv_files: nextFiles });
}));

/**
 * POST /api/samples/upload —— 上位机直传核心接口
 * 事务内写 ds_samples + ds_sample_frames，并计算全部统计特征。
 */
router.post('/samples/upload', requireToken, wrap(async (req, res) => {
  const body = req.body || {};
  const rawFrames = body.frames ?? body.frames_json ?? body.series;
  if (!Array.isArray(rawFrames) || rawFrames.length === 0) {
    throw badRequest('frames 必须是非空数组');
  }
  if (rawFrames.length > 200000) throw badRequest('单次上传帧数上限 200000');

  const startedAtGuess = toNum(body.started_at, null);
  const baselineEndAt = toNum(body.baseline_end_at, null);
  const exposureEndAt = toNum(body.exposure_end_at, null);
  const stamped = rawFrames.map((raw, i) => {
    if (raw && raw.phase) return raw;
    const rel = toNum(raw?.rel_ms, 0) ?? 0;
    const abs = startedAtGuess !== null ? startedAtGuess + rel : null;
    return assignPhaseByTime({ ...raw, __absMs: abs }, { baselineEndAt, exposureEndAt });
  });
  const frames = normalizeFrames(stamped);

  // batch_id 已存在则直接用；否则交给 persistSample -> resolveBatch 处理
  // （batch 对象自动建批次 / batch_code 查已有批次）
  let batchRef = { id: null, batch_code: null };
  if (body.batch_id) {
    const id = toInt(body.batch_id, null, { min: 1 });
    if (!id) throw badRequest('batch_id 非法');
    batchRef = { id };
  }

  const out = await persistSample(
    body,
    frames,
    batchRef,
    clampStr(body.source_client, 32) || 'qt-host',
  );
  return res.status(201).json({ ok: true, ...out });
}));

/* ------------------------------- CSV / JSONL 导入 ------------------------------- */

const COLUMN_ALIASES = {
  rel_ms: ['rel_ms', 'relms', 't_ms', 'ms', 'offset_ms', 'time_ms'],
  phase: ['phase', 'stage', 'segment'],
  temp_c: ['temp_c', 'temp', 'temperature', 'bme_temp_c'],
  humidity_pct: ['humidity_pct', 'humidity', 'humi', 'rh', 'humidity_percent'],
  pressure_hpa: ['pressure_hpa', 'pressure', 'press_hpa'],
  gas_kohm: ['gas_kohm', 'rs_kohm', 'gas', 'rs', 'gas_resistance_kohm'],
  co2_ppm: ['co2_ppm', 'co2', 'co2_conc_ppm'],
  scd41_temp_c: ['scd41_temp_c', 'scd_temp_c'],
  scd41_humi_pct: ['scd41_humi_pct', 'scd_humi_pct'],
  nh3_kohm: ['nh3_kohm', 'nh3'],
  heat_stable: ['heat_stable', 'stable', 'heated'],
};

function buildHeaderMap(header) {
  const map = {};
  header.forEach((h, idx) => {
    const key = String(h || '').trim().toLowerCase();
    for (const [field, aliases] of Object.entries(COLUMN_ALIASES)) {
      if (aliases.includes(key) && map[field] === undefined) map[field] = idx;
    }
  });
  return map;
}

function framesFromCsv(text) {
  const rows = parseCsv(text);
  if (rows.length < 2) throw badRequest('CSV 至少需要表头 + 1 行数据');
  const header = rows[0].map((h) => String(h).trim());
  const map = buildHeaderMap(header);
  if (map.gas_kohm === undefined && map.temp_c === undefined) {
    throw badRequest(`CSV 未识别到传感器列，表头为：${header.join(', ')}`);
  }
  const pick = (row, field) => (map[field] === undefined ? undefined : row[map[field]]);
  const frames = rows.slice(1).map((row) => {
    const o = {};
    for (const field of Object.keys(COLUMN_ALIASES)) o[field] = pick(row, field);
    return o;
  });
  return frames;
}

function framesFromJsonl(text, baseStartedAt) {
  const lines = text.split(/\r?\n/).map((l) => l.trim()).filter(Boolean);
  if (!lines.length) throw badRequest('JSONL 为空');
  const frames = [];
  let meta = null;
  for (const line of lines) {
    let obj;
    try {
      obj = JSON.parse(line);
    } catch {
      throw badRequest(`JSONL 第 ${frames.length + 1} 行不是合法 JSON`);
    }
    if (obj && Array.isArray(obj.frames)) {
      meta = obj.meta || obj;
      for (const f of obj.frames) frames.push(f);
    } else if (obj && obj.type === 'meta') {
      meta = obj;
    } else {
      frames.push(obj);
    }
  }
  return { frames, meta, baseStartedAt };
}

function sniffFormat(filename, content) {
  const name = String(filename || '').toLowerCase();
  if (name.endsWith('.jsonl') || name.endsWith('.ndjson') || name.endsWith('.json')) return 'jsonl';
  if (name.endsWith('.csv') || name.endsWith('.txt')) return 'csv';
  const head = content.slice(0, 4096).trimStart();
  if (head.startsWith('{') || head.startsWith('[')) return 'jsonl';
  return 'csv';
}

/**
 * POST /api/samples/import —— 网页拖拽 CSV / JSONL 离线导入
 * body: { filename, content, batch_id | batch, [标签字段...] }
 */
router.post('/samples/import', requireToken, wrap(async (req, res) => {
  const body = req.body || {};
  const content = typeof body.content === 'string' ? body.content : '';
  if (!content.trim()) throw badRequest('content 为空（请传文件文本内容）');
  if (content.length > 32 * 1024 * 1024) throw badRequest('文件过大（上限 32MB）');

  const format = body.format && ['csv', 'jsonl'].includes(body.format)
    ? body.format
    : sniffFormat(body.filename, content);

  let rawFrames;
  let meta = null;
  if (format === 'jsonl') {
    const parsed = framesFromJsonl(content, toNum(body.started_at, null));
    rawFrames = parsed.frames;
    meta = parsed.meta;
  } else {
    rawFrames = framesFromCsv(content);
  }
  if (!rawFrames.length) throw badRequest('未解析到任何数据行');
  if (rawFrames.length > 200000) throw badRequest('单次导入帧数上限 200000');

  // 文件内 meta 可补充设备信息，但请求体显式字段优先
  const merged = { ...body };
  if (meta && typeof meta === 'object') {
    for (const k of ['device_id', 'fw_version', 'started_at', 'ended_at', 'source_client', 'heater_profile', 'fan_pwm']) {
      if (merged[k] === undefined && meta[k] !== undefined) merged[k] = meta[k];
    }
  }
  merged.source_client = merged.source_client || 'csv-import';

  const startedAtGuess = toNum(merged.started_at, null);
  const stamped = rawFrames.map((raw) => {
    const rel = toNum(raw?.rel_ms, null);
    const abs = startedAtGuess !== null && rel !== null ? startedAtGuess + rel : null;
    return abs !== null ? { ...raw, __absMs: abs } : raw;
  });
  if (startedAtGuess !== null) {
    const baselineEndAt = toNum(merged.baseline_end_at, null);
    const exposureEndAt = toNum(merged.exposure_end_at, null);
    for (let i = 0; i < stamped.length; i += 1) {
      if (!stamped[i].phase && stamped[i].__absMs) {
        stamped[i] = assignPhaseByTime(stamped[i], { baselineEndAt, exposureEndAt });
      }
    }
  }
  const frames = normalizeFrames(stamped);
  // rel_ms 缺列时按 1Hz 兜底（仅当全部为 0）
  if (frames.every((f) => f.rel_ms === 0) && frames.length > 1) {
    frames.forEach((f, i) => { f.rel_ms = i * 1000; });
  }

  const batchRef = body.batch_id || body.batch
    ? { id: body.batch_id ? toInt(body.batch_id, null, { min: 1 }) : null }
    : { id: null };
  const out = await persistSample(merged, frames, batchRef, 'csv-import');
  res.status(201).json({ ok: true, format, ...out });
}));

export default router;

/** 供其它模块复用 */
export { SAMPLE_COLS, csvCell };
