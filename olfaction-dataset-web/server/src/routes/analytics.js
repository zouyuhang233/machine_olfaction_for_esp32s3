import { Router } from 'express';
import { q } from '../db.js';
import { wrap, toInt, toNum } from '../util.js';

const router = Router();

function quantile(sorted, p) {
  if (!sorted.length) return null;
  const idx = (sorted.length - 1) * p;
  const lo = Math.floor(idx);
  const hi = Math.ceil(idx);
  if (lo === hi) return sorted[lo];
  return sorted[lo] + (sorted[hi] - sorted[lo]) * (idx - lo);
}

function box(values, digits = 4) {
  const v = values.filter((x) => Number.isFinite(x)).sort((a, b) => a - b);
  if (!v.length) return null;
  const r = (x) => (x === null ? null : Math.round(x * 10 ** digits) / 10 ** digits);
  return {
    n: v.length,
    min: r(v[0]),
    q1: r(quantile(v, 0.25)),
    median: r(quantile(v, 0.5)),
    q3: r(quantile(v, 0.75)),
    max: r(v[v.length - 1]),
    mean: r(v.reduce((a, b) => a + b, 0) / v.length),
  };
}

/** GET /api/analytics —— 类别分布 / 域偏移 / 特征分布 / split 占比（支持 excludeBlank 与 qc_status 筛选） */
router.get('/analytics', wrap(async (req, res) => {
  const limitScatter = toInt(req.query.scatterLimit, 600, { min: 50, max: 3000 });
  const excludeBlank = req.query.excludeBlank === '1' || req.query.excludeBlank === 'true';
  const qcFilter = ['pending', 'verified', 'rejected'].includes(String(req.query.qc_status || ''))
    ? String(req.query.qc_status)
    : '';

  const sampleWhereParts = [];
  const sampleParams = [];
  if (excludeBlank) sampleWhereParts.push("b.food_category <> 'blank'");
  if (qcFilter) {
    sampleWhereParts.push('s.qc_status = ?');
    sampleParams.push(qcFilter);
  }
  const sampleWhere = sampleWhereParts.length ? `WHERE ${sampleWhereParts.join(' AND ')}` : '';
  const sampleAnd = sampleWhereParts.length ? `AND ${sampleWhereParts.join(' AND ')}` : '';
  const batchWhere = excludeBlank ? "WHERE b.food_category <> 'blank'" : '';

  const [catRows, freshRows, catFreshRows, domainRows, splitRows, sourceRows, qcRows] = await Promise.all([
    q(`SELECT b.food_category, COUNT(DISTINCT b.id) AS batches, COUNT(s.id) AS samples
       FROM ds_batches b
       LEFT JOIN ds_samples s ON s.batch_id = b.id ${qcFilter ? 'AND s.qc_status = ?' : ''}
       ${batchWhere}
       GROUP BY b.food_category`, qcFilter ? [qcFilter] : []),
    q(`SELECT s.freshness_level, COUNT(*) AS n
       FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
       ${sampleWhere}
       GROUP BY s.freshness_level`, sampleParams),
    q(`SELECT b.food_category, s.freshness_level, COUNT(*) AS n
       FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
       ${sampleWhere}
       GROUP BY b.food_category, s.freshness_level`, sampleParams),
    q(`SELECT b.env_domain,
              COUNT(s.id) AS samples,
              AVG(s.gas_kohm_mean) AS gas_mean,
              AVG(s.co2_ppm_mean) AS co2_mean,
              AVG(s.temp_c_mean) AS temp_mean,
              AVG(s.humidity_pct_mean) AS humidity_mean,
              AVG(s.gas_ratio_min) AS ratio_mean
       FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
       ${sampleWhere}
       GROUP BY b.env_domain`, sampleParams),
    q(`SELECT b.dataset_split, COUNT(*) AS batches FROM ds_batches b ${batchWhere} GROUP BY b.dataset_split`),
    q(`SELECT s.source_client, COUNT(*) AS n
       FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
       ${sampleWhere}
       GROUP BY s.source_client`, sampleParams),
    q(`SELECT s.qc_status, COUNT(*) AS n
       FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
       ${excludeBlank ? "WHERE b.food_category <> 'blank'" : ''}
       GROUP BY s.qc_status`),
  ]);

  const scatterRows = await q(
    `SELECT s.temp_c_mean AS temp, s.gas_kohm_mean AS gas, s.gas_ratio_min AS ratio_min,
            s.co2_ppm_mean AS co2, s.co2_ppm_max AS co2_max,
            s.humidity_pct_mean AS hum, s.abs_humidity_gm3 AS ah,
            s.freshness_level AS level, b.food_category AS category, b.food_sub_name AS sub_name,
            b.env_domain AS domain, s.sample_code, s.id
     FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
     WHERE s.temp_c_mean IS NOT NULL AND s.gas_kohm_mean IS NOT NULL ${sampleAnd}
     ORDER BY s.id DESC LIMIT ?`,
    [...sampleParams, limitScatter],
  );

  const gasRows = await q(
    `SELECT s.freshness_level AS level, s.gas_kohm_mean AS v
     FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
     WHERE s.gas_kohm_mean IS NOT NULL ${sampleAnd}`,
    sampleParams,
  );
  const ratioRows = await q(
    `SELECT s.freshness_level AS level, s.gas_ratio_min AS v
     FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
     WHERE s.gas_ratio_min IS NOT NULL ${sampleAnd}`,
    sampleParams,
  );
  const co2Rows = await q(
    `SELECT s.freshness_level AS level, s.co2_ppm_mean AS v
     FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
     WHERE s.co2_ppm_mean IS NOT NULL ${sampleAnd}`,
    sampleParams,
  );

  const rsByLevel = {};
  const ratioByLevel = {};
  const co2ByLevel = {};
  for (const lv of ['fresh', 'sub_fresh', 'spoiled', 'na']) {
    rsByLevel[lv] = box(gasRows.filter((r) => r.level === lv).map((r) => Number(r.v)));
    ratioByLevel[lv] = box(ratioRows.filter((r) => r.level === lv).map((r) => Number(r.v)), 4);
    co2ByLevel[lv] = box(co2Rows.filter((r) => r.level === lv).map((r) => Number(r.v)), 2);
  }

  const catMap = new Map(catRows.map((r) => [r.food_category, r]));
  const categories = ['meat', 'fruit', 'vegetable', 'blank', 'mixed'].map((c) => ({
    category: c,
    batches: Number(catMap.get(c)?.batches ?? 0),
    samples: Number(catMap.get(c)?.samples ?? 0),
  }));

  const levels = ['fresh', 'sub_fresh', 'spoiled', 'na'];
  const freshness = Object.fromEntries(levels.map((l) => [l, 0]));
  for (const r of freshRows) freshness[r.freshness_level] = Number(r.n);

  const matrix = categories.map((c) => {
    const counts = Object.fromEntries(levels.map((l) => [l, 0]));
    for (const r of catFreshRows) {
      if (r.food_category === c.category) counts[r.freshness_level] = Number(r.n);
    }
    return { category: c.category, counts };
  });

  const split = { train: 0, val: 0, test: 0, unassigned: 0 };
  for (const r of splitRows) split[r.dataset_split] = Number(r.batches);

  const sources = sourceRows.map((r) => ({ source_client: r.source_client, n: Number(r.n) }));
  const qc = { pending: 0, verified: 0, rejected: 0 };
  for (const r of qcRows) qc[r.qc_status] = Number(r.n);

  res.json({
    ok: true,
    categories,
    freshness,
    levels,
    matrix,
    domain: domainRows.map((r) => ({
      env_domain: r.env_domain,
      samples: Number(r.samples),
      gas_mean: toNum(r.gas_mean),
      co2_mean: toNum(r.co2_mean),
      temp_mean: toNum(r.temp_mean),
      humidity_mean: toNum(r.humidity_mean),
      ratio_mean: toNum(r.ratio_mean),
    })),
    split,
    sources,
    qc,
    scatter: scatterRows.map((r) => ({
      id: r.id,
      sample_code: r.sample_code,
      sub_name: r.sub_name || null,
      temp: toNum(r.temp),
      gas: toNum(r.gas),
      ratio_min: toNum(r.ratio_min),
      co2: toNum(r.co2),
      co2_max: toNum(r.co2_max),
      hum: toNum(r.hum),
      ah: toNum(r.ah),
      level: r.level,
      category: r.category,
      domain: r.domain,
    })),
    rsByLevel,
    ratioByLevel,
    co2ByLevel,
  });
}));

export default router;
