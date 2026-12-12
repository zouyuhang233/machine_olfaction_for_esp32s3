import { Router } from 'express';
import { q, q1, withTx } from '../db.js';
import { requireToken } from '../auth.js';
import {
  badRequest, buildBatchCode, clampStr, conflict, FOOD_CATEGORIES, ENV_DOMAINS, SPLITS,
  jsonOrNull, notFound, nowMs, oneOf, toInt, toNum, wrap,
} from '../util.js';

const router = Router();

const SELECT_BASE = `
  SELECT b.id, b.batch_code, b.food_category, b.food_sub_code, b.food_sub_name, b.env_domain,
         b.storage_temp_target_c, b.weight_g, b.container_type, b.dataset_split, b.origin_note,
         b.created_at,
         COALESCE(s.sample_count, 0)  AS sample_count,
         COALESCE(s.verified_count, 0) AS verified_count,
         COALESCE(s.frame_count, 0)   AS frame_count,
         COALESCE(s.spoiled_count, 0) AS spoiled_count,
         COALESCE(s.fresh_count, 0)   AS fresh_count,
         COALESCE(s.sub_fresh_count, 0) AS sub_fresh_count
  FROM ds_batches b
  LEFT JOIN (
    SELECT batch_id,
           COUNT(*) AS sample_count,
           SUM(qc_status = 'verified') AS verified_count,
           SUM(frame_count) AS frame_count,
           SUM(freshness_level = 'spoiled') AS spoiled_count,
           SUM(freshness_level = 'fresh') AS fresh_count,
           SUM(freshness_level = 'sub_fresh') AS sub_fresh_count
    FROM ds_samples GROUP BY batch_id
  ) s ON s.batch_id = b.id
`;

/** GET /api/batches —— 列表（支持大类 / 域 / split / 关键字筛选） */
router.get('/batches', wrap(async (req, res) => {
  const where = [];
  const params = [];
  const category = oneOf(req.query.category, FOOD_CATEGORIES, 'category');
  const domain = oneOf(req.query.env_domain, ENV_DOMAINS, 'env_domain');
  const split = oneOf(req.query.split, SPLITS, 'split');
  if (category) { where.push('b.food_category = ?'); params.push(category); }
  if (domain) { where.push('b.env_domain = ?'); params.push(domain); }
  if (split) { where.push('b.dataset_split = ?'); params.push(split); }
  const kw = clampStr(req.query.q, 64);
  if (kw) {
    where.push('(b.batch_code LIKE ? OR b.food_sub_name LIKE ? OR b.food_sub_code LIKE ?)');
    const like = `%${kw}%`;
    params.push(like, like, like);
  }
  const sql = `${SELECT_BASE} ${where.length ? `WHERE ${where.join(' AND ')}` : ''} ORDER BY b.id DESC LIMIT 500`;
  const items = await q(sql, params);
  const total = await q1('SELECT COUNT(*) AS n FROM ds_batches');
  res.json({ ok: true, total: total?.n ?? 0, count: items.length, items });
}));

/** GET /api/batches/:id —— 详情 */
router.get('/batches/:id', wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  if (!id) throw badRequest('批次 id 非法');
  const row = await q1(`${SELECT_BASE} WHERE b.id = ?`, [id]);
  if (!row) throw notFound('批次不存在');
  res.json({ ok: true, item: row });
}));

/** POST /api/batches —— 新建批次 */
router.post('/batches', requireToken, wrap(async (req, res) => {
  const body = req.body || {};
  const foodCategory = oneOf(body.food_category, FOOD_CATEGORIES, 'food_category', { required: true });
  const envDomain = oneOf(body.env_domain, ENV_DOMAINS, 'env_domain') || 'fridge_4c';
  const split = oneOf(body.dataset_split, SPLITS, 'dataset_split') || 'unassigned';
  let batchCode = clampStr(body.batch_code, 64);
  if (!batchCode) {
    batchCode = buildBatchCode({ foodCategory, foodSubCode: body.food_sub_code });
  }
  const dup = await q1('SELECT id FROM ds_batches WHERE batch_code = ?', [batchCode]);
  if (dup) throw conflict(`批次编码已存在：${batchCode}`, { id: dup.id });

  const r = await q(
    `INSERT INTO ds_batches
      (batch_code, food_category, food_sub_code, food_sub_name, env_domain, storage_temp_target_c,
       weight_g, container_type, dataset_split, origin_note, created_at)
     VALUES (?,?,?,?,?,?,?,?,?,?,?)`,
    [
      batchCode, foodCategory, clampStr(body.food_sub_code, 32), clampStr(body.food_sub_name, 64),
      envDomain, toNum(body.storage_temp_target_c), toNum(body.weight_g),
      clampStr(body.container_type, 32), split, clampStr(body.origin_note, 255), nowMs(),
    ],
  );
  const item = await q1(`${SELECT_BASE} WHERE b.id = ?`, [r.insertId]);
  res.status(201).json({ ok: true, item });
}));

const BATCH_PATCHABLE = new Set([
  'batch_code', 'food_category', 'food_sub_code', 'food_sub_name', 'env_domain',
  'storage_temp_target_c', 'weight_g', 'container_type', 'dataset_split', 'origin_note',
]);

/** PATCH /api/batches/:id —— 更新批次 */
router.patch('/batches/:id', requireToken, wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  if (!id) throw badRequest('批次 id 非法');
  const exists = await q1('SELECT id, batch_code FROM ds_batches WHERE id = ?', [id]);
  if (!exists) throw notFound('批次不存在');

  const body = req.body || {};
  const sets = [];
  const params = [];
  const push = (col, val) => { sets.push(`${col} = ?`); params.push(val); };

  if (body.food_category !== undefined) push('food_category', oneOf(body.food_category, FOOD_CATEGORIES, 'food_category', { required: true }));
  if (body.env_domain !== undefined) push('env_domain', oneOf(body.env_domain, ENV_DOMAINS, 'env_domain'));
  if (body.dataset_split !== undefined) push('dataset_split', oneOf(body.dataset_split, SPLITS, 'dataset_split', { required: true }));
  if (body.batch_code !== undefined) {
    const code = clampStr(body.batch_code, 64);
    if (!code) throw badRequest('batch_code 不能为空');
    if (code !== exists.batch_code) {
      const dup = await q1('SELECT id FROM ds_batches WHERE batch_code = ? AND id <> ?', [code, id]);
      if (dup) throw conflict(`批次编码已存在：${code}`);
    }
    push('batch_code', code);
  }
  if (body.food_sub_code !== undefined) push('food_sub_code', clampStr(body.food_sub_code, 32));
  if (body.food_sub_name !== undefined) push('food_sub_name', clampStr(body.food_sub_name, 64));
  if (body.container_type !== undefined) push('container_type', clampStr(body.container_type, 32));
  if (body.origin_note !== undefined) push('origin_note', clampStr(body.origin_note, 255));
  if (body.storage_temp_target_c !== undefined) push('storage_temp_target_c', toNum(body.storage_temp_target_c));
  if (body.weight_g !== undefined) push('weight_g', toNum(body.weight_g));

  if (!sets.length) throw badRequest('没有可更新的字段');
  for (const k of Object.keys(body)) {
    if (!BATCH_PATCHABLE.has(k)) {
      // 未知字段忽略，但显式告知，避免上位机以为写入成功
      res.locals.ignored = [...(res.locals.ignored || []), k];
    }
  }
  params.push(id);
  await q(`UPDATE ds_batches SET ${sets.join(', ')} WHERE id = ?`, params);
  const item = await q1(`${SELECT_BASE} WHERE b.id = ?`, [id]);
  res.json({ ok: true, item, ignored: res.locals.ignored || [] });
}));

/** DELETE /api/batches/:id —— 删除批次（默认拒绝删除仍有样本的批次） */
router.delete('/batches/:id', requireToken, wrap(async (req, res) => {
  const id = toInt(req.params.id, null, { min: 1 });
  if (!id) throw badRequest('批次 id 非法');
  const exists = await q1('SELECT id, batch_code FROM ds_batches WHERE id = ?', [id]);
  if (!exists) throw notFound('批次不存在');
  const cnt = await q1('SELECT COUNT(*) AS n FROM ds_samples WHERE batch_id = ?', [id]);
  const force = String(req.query.force || '') === 'true' || req.body?.force === true;
  if (cnt.n > 0 && !force) {
    throw conflict(`批次下仍有 ${cnt.n} 条样本，如需级联删除请传 force=true`, { samples: cnt.n });
  }
  const out = await withTx(async (conn) => {
    let frames = 0;
    if (cnt.n > 0) {
      const [fr] = await conn.query(
        'DELETE f FROM ds_sample_frames f JOIN ds_samples s ON s.id = f.sample_id WHERE s.batch_id = ?',
        [id],
      );
      frames = fr.affectedRows;
      await conn.query('DELETE FROM ds_samples WHERE batch_id = ?', [id]);
    }
    await conn.query('DELETE FROM ds_batches WHERE id = ?', [id]);
    return { samples: cnt.n, frames };
  });
  res.json({ ok: true, deleted: { batch_code: exists.batch_code, ...out } });
}));

/** 确定性伪随机（可复现切分） */
function mulberry32(seed) {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6D2B79F5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

function shuffle(arr, rnd) {
  const a = arr.slice();
  for (let i = a.length - 1; i > 0; i -= 1) {
    const j = Math.floor(rnd() * (i + 1));
    [a[i], a[j]] = [a[j], a[i]];
  }
  return a;
}

/**
 * POST /api/batches/auto-split
 * 按物理批次分层（每个食物大类内）随机切分 70/15/15，批次整体不跨 split，杜绝样本泄露。
 */
router.post('/batches/auto-split', requireToken, wrap(async (req, res) => {
  const body = req.body || {};
  const ratios = {
    train: toNum(body.train, 0.7),
    val: toNum(body.val, 0.15),
    test: toNum(body.test, 0.15),
  };
  const sum = ratios.train + ratios.val + ratios.test;
  if (!(sum > 0) || ratios.train < 0 || ratios.val < 0 || ratios.test < 0)
    throw badRequest('切分比例非法：train/val/test 必须 >= 0 且总和 > 0');
  ratios.train /= sum;
  ratios.val /= sum;
  ratios.test /= sum;

  const seed = toInt(body.seed, Math.floor(Math.random() * 1e9), { min: 0 });
  const onlyCategory = oneOf(body.category, FOOD_CATEGORIES, 'category');

  const rows = await q(
    `SELECT id, batch_code, food_category FROM ds_batches
     ${onlyCategory ? 'WHERE food_category = ?' : ''} ORDER BY id ASC`,
    onlyCategory ? [onlyCategory] : [],
  );
  if (!rows.length) return res.json({ ok: true, updated: 0, split: { train: 0, val: 0, test: 0 }, perCategory: {} });

  const rnd = mulberry32(seed);
  const byCat = new Map();
  for (const r of rows) {
    if (!byCat.has(r.food_category)) byCat.set(r.food_category, []);
    byCat.get(r.food_category).push(r);
  }

  const plan = [];
  const perCategory = {};
  for (const [cat, list] of byCat) {
    const shuffled = shuffle(list, rnd);
    const n = shuffled.length;
    // 小样本优先保证 train/val 至少 1 条；n<3 时全部进 train
    let nTrain = Math.max(1, Math.round(n * ratios.train));
    let nVal = Math.round(n * ratios.val);
    if (n >= 3 && ratios.val > 0) nVal = Math.max(1, nVal);
    if (n >= 3 && ratios.test > 0 && n - nTrain - nVal <= 0) {
      if (nTrain > 1) nTrain -= 1;
      else nVal = Math.max(0, nVal - 1);
    }
    let nTest = Math.max(0, n - nTrain - nVal);
    if (n >= 3 && ratios.test > 0 && nTest === 0 && n - nTrain > 1) {
      nTrain -= 1;
      nTest = 1;
    }
    if (n < 3) { nTrain = n; nVal = 0; nTest = 0; }

    let i = 0;
    for (; i < nTrain; i += 1) plan.push([shuffled[i].id, 'train']);
    for (; i < nTrain + nVal; i += 1) plan.push([shuffled[i].id, 'val']);
    for (; i < n; i += 1) plan.push([shuffled[i].id, 'test']);
    perCategory[cat] = { total: n, train: nTrain, val: nVal, test: nTest };
  }

  await withTx(async (conn) => {
    for (const [id, split] of plan) {
      await conn.query('UPDATE ds_batches SET dataset_split = ? WHERE id = ?', [split, id]);
    }
  });

  const splitCounts = { train: 0, val: 0, test: 0 };
  for (const [, s] of plan) splitCounts[s] += 1;

  res.json({
    ok: true,
    seed,
    updated: plan.length,
    ratios,
    split: splitCounts,
    perCategory,
    note: '切分以「物理批次」为最小单位，同批次样本不会跨 split；如需复现请记录 seed。',
  });
}));

export default router;
