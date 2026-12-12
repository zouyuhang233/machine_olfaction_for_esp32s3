import crypto from 'node:crypto';
import { Router } from 'express';
import { q, q1 } from '../db.js';
import { requireToken } from '../auth.js';
import {
  badRequest, clampStr, conflict, ENV_DOMAINS, FOOD_CATEGORIES, jsonOrNull, notFound, nowMs,
  oneOf, parseJson, QC_STATUS, SPLITS, toInt, wrap,
} from '../util.js';

const router = Router();

/** 由筛选条件构造 WHERE（与导出保持同一语义） */
export function sampleFilter(src = {}) {
  const where = [];
  const params = [];
  const qc = oneOf(src.qc_status, QC_STATUS, 'qc_status');
  const split = oneOf(src.split ?? src.dataset_split, SPLITS, 'split');
  const category = oneOf(src.category ?? src.food_category, FOOD_CATEGORIES, 'category');
  const domain = oneOf(src.env_domain, ENV_DOMAINS, 'env_domain');
  const batchId = toInt(src.batch_id, null, { min: 1 });
  if (qc) { where.push('s.qc_status = ?'); params.push(qc); }
  if (split) { where.push('b.dataset_split = ?'); params.push(split); }
  if (category) { where.push('b.food_category = ?'); params.push(category); }
  if (domain) { where.push('b.env_domain = ?'); params.push(domain); }
  if (batchId) { where.push('s.batch_id = ?'); params.push(batchId); }
  return { whereSql: where.length ? `WHERE ${where.join(' AND ')}` : '', params, used: { qc, split, category, domain, batchId } };
}

function autoTag() {
  const d = new Date(Date.now() + 8 * 3600 * 1000);
  const p = (v) => String(v).padStart(2, '0');
  return `v${d.getUTCFullYear()}${p(d.getUTCMonth() + 1)}${p(d.getUTCDate())}-${p(d.getUTCHours())}${p(d.getUTCMinutes())}`;
}

/** GET /api/versions —— 版本列表 */
router.get('/versions', wrap(async (req, res) => {
  const items = await q(
    `SELECT v.*, (SELECT COUNT(*) FROM ds_model_runs r WHERE r.version_id = v.id) AS model_run_count
     FROM ds_dataset_versions v ORDER BY v.id DESC LIMIT 200`,
  );
  res.json({
    ok: true,
    items: items.map((v) => ({
      ...v,
      filter_json: parseJson(v.filter_json),
      class_dist_json: parseJson(v.class_dist_json),
    })),
  });
}));

/** GET /api/versions/:id —— 版本详情 + 评估记录 */
router.get('/versions/:id', wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  if (!id) throw badRequest('版本 id 非法');
  const v = await q1('SELECT * FROM ds_dataset_versions WHERE id = ?', [id]);
  if (!v) throw notFound('版本不存在');
  const runs = await q(
    'SELECT * FROM ds_model_runs WHERE version_id = ? ORDER BY id DESC',
    [id],
  );
  res.json({
    ok: true,
    item: {
      ...v,
      filter_json: parseJson(v.filter_json),
      class_dist_json: parseJson(v.class_dist_json),
    },
    runs: runs.map((r) => ({ ...r, confusion_matrix_json: parseJson(r.confusion_matrix_json) })),
  });
}));

/**
 * POST /api/versions —— 冻结当前筛选结果为一个可复现版本快照
 * body: { version_tag?, description?, qc_status?, split?, category?, env_domain? }
 */
router.post('/versions', requireToken, wrap(async (req, res) => {
  const body = req.body || {};
  const filter = sampleFilter(body);
  const rows = await q(
    `SELECT s.id, s.sample_code, s.frame_count, s.freshness_level, b.food_category,
            b.dataset_split, b.id AS batch_id
     FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
     ${filter.whereSql}`,
    filter.params,
  );
  if (!rows.length) throw badRequest('当前筛选条件下没有样本，无法冻结版本');

  const versionTag = clampStr(body.version_tag, 64) || autoTag();
  const dup = await q1('SELECT id FROM ds_dataset_versions WHERE version_tag = ?', [versionTag]);
  if (dup) throw conflict(`版本号已存在：${versionTag}`, { id: dup.id });

  const batches = new Set(rows.map((r) => r.batch_id));
  const splitCount = { train: 0, val: 0, test: 0, unassigned: 0 };
  const classDist = { by_category: {}, by_freshness: {}, by_split_category: {} };
  for (const r of rows) {
    splitCount[r.dataset_split] = (splitCount[r.dataset_split] || 0) + 1;
    classDist.by_category[r.food_category] = (classDist.by_category[r.food_category] || 0) + 1;
    classDist.by_freshness[r.freshness_level] = (classDist.by_freshness[r.freshness_level] || 0) + 1;
    const key = `${r.dataset_split}:${r.food_category}`;
    classDist.by_split_category[key] = (classDist.by_split_category[key] || 0) + 1;
  }

  // 清单指纹：按 id 升序排列（id + code + 帧数），保证同样数据得到同样 sha256
  const manifest = rows
    .slice()
    .sort((a, b) => a.id - b.id)
    .map((r) => `${r.id}|${r.sample_code}|${r.frame_count}`)
    .join('\n');
  const sha256 = crypto.createHash('sha256').update(manifest, 'utf8').digest('hex');

  const r = await q(
    `INSERT INTO ds_dataset_versions
      (version_tag, description, filter_json, total_batches, total_samples,
       train_count, val_count, test_count, class_dist_json, sha256_manifest, created_at)
     VALUES (?,?,?,?,?,?,?,?,?,?,?)`,
    [
      versionTag, clampStr(body.description, 255), jsonOrNull(filter.used),
      batches.size, rows.length,
      splitCount.train || 0, splitCount.val || 0, splitCount.test || 0,
      jsonOrNull(classDist), sha256, nowMs(),
    ],
  );
  const item = await q1('SELECT * FROM ds_dataset_versions WHERE id = ?', [r.insertId]);
  res.status(201).json({
    ok: true,
    item: { ...item, filter_json: parseJson(item.filter_json), class_dist_json: parseJson(item.class_dist_json) },
  });
}));

/** GET /api/model-runs —— 算法评估记录 */
router.get('/model-runs', wrap(async (req, res) => {
  const versionId = toInt(req.query.version_id, null, { min: 1 });
  const items = await q(
    `SELECT r.*, v.version_tag FROM ds_model_runs r
     LEFT JOIN ds_dataset_versions v ON v.id = r.version_id
     ${versionId ? 'WHERE r.version_id = ?' : ''}
     ORDER BY r.id DESC LIMIT 200`,
    versionId ? [versionId] : [],
  );
  res.json({ ok: true, items: items.map((r) => ({ ...r, confusion_matrix_json: parseJson(r.confusion_matrix_json) })) });
}));

/** POST /api/model-runs —— 登记一次算法评估 */
router.post('/model-runs', requireToken, wrap(async (req, res) => {
  const body = req.body || {};
  const modelName = clampStr(body.model_name, 64);
  if (!modelName) throw badRequest('model_name 必填');
  const versionId = toInt(body.version_id, null, { min: 1 });
  if (versionId) {
    const v = await q1('SELECT id FROM ds_dataset_versions WHERE id = ?', [versionId]);
    if (!v) throw badRequest(`version_id=${versionId} 不存在`);
  }
  const r = await q(
    `INSERT INTO ds_model_runs
      (version_id, model_name, accuracy, macro_f1, confusion_matrix_json, flash_kb, latency_ms, note, created_at)
     VALUES (?,?,?,?,?,?,?,?,?)`,
    [
      versionId, modelName, toNumOrNull(body.accuracy), toNumOrNull(body.macro_f1),
      jsonOrNull(body.confusion_matrix ?? body.confusion_matrix_json),
      toNumOrNull(body.flash_kb), toNumOrNull(body.latency_ms),
      clampStr(body.note, 255), nowMs(),
    ],
  );
  const item = await q1('SELECT * FROM ds_model_runs WHERE id = ?', [r.insertId]);
  res.status(201).json({ ok: true, item });
}));

function toNumOrNull(v) {
  if (v === null || v === undefined || v === '') return null;
  const n = Number(v);
  return Number.isFinite(n) ? n : null;
}

export default router;
