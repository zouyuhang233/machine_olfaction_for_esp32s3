import { Router } from 'express';
import { q, q1 } from '../db.js';
import { wrap } from '../util.js';

const router = Router();

const PRESENCE_URL = process.env.PRESENCE_URL || 'http://127.0.0.1:3015/api/presence';
const BATCH_TARGET = { meat: 30, fruit: 30, vegetable: 30 };

const CATEGORY_LABEL = {
  meat: '肉类', fruit: '水果', vegetable: '蔬菜', blank: '空白对照', mixed: '混合',
};

export const FOOD_TARGET_TOTAL = 90;

/** 设备在线态：转发本机 host-h5-relay 的 /api/presence，失败不伪造在线 */
async function readPresence() {
  try {
    const res = await fetch(PRESENCE_URL, { signal: AbortSignal.timeout(2500) });
    if (!res.ok) return { online: false, error: `presence HTTP ${res.status}` };
    const data = await res.json();
    const d = data?.device || {};
    return {
      online: Boolean(d.online),
      id: d.id ?? null,
      fw: d.fw ?? null,
      since: d.since ?? null,
      lastSeen: d.lastSeen ?? null,
      viewers: data?.viewers ?? null,
      relayNow: data?.now ?? null,
    };
  } catch {
    return { online: false };
  }
}

/** GET /api/overview —— 首页真实统计 */
router.get('/overview', wrap(async (req, res) => {
  const [
    batchTotal,
    sampleTotal,
    qcRows,
    frameTotal,
    catRows,
    matrixRows,
    splitRows,
    snapshot,
    presence,
  ] = await Promise.all([
    q1('SELECT COUNT(*) AS n FROM ds_batches'),
    q1('SELECT COUNT(*) AS n FROM ds_samples'),
    q(`SELECT qc_status, COUNT(*) AS n FROM ds_samples GROUP BY qc_status`),
    q1('SELECT COALESCE(SUM(frame_count),0) AS n, COALESCE(SUM(frame_count),0) AS frames FROM ds_samples'),
    q(`SELECT b.food_category,
              COUNT(DISTINCT b.id) AS batches,
              COUNT(s.id) AS samples,
              SUM(s.freshness_level = 'fresh') AS fresh,
              SUM(s.freshness_level = 'sub_fresh') AS sub_fresh,
              SUM(s.freshness_level = 'spoiled') AS spoiled
       FROM ds_batches b LEFT JOIN ds_samples s ON s.batch_id = b.id
       GROUP BY b.food_category`),
    q(`SELECT b.food_category, s.freshness_level, COUNT(*) AS n
       FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
       GROUP BY b.food_category, s.freshness_level`),
    q(`SELECT dataset_split, COUNT(*) AS batches FROM ds_batches GROUP BY dataset_split`),
    q1(`SELECT id, device_id, recorded_at, temp_c, humidity_pct, pressure_hpa, gas_kohm,
               co2_ppm, scd41_temp_c, scd41_humi_pct, heat_stable, gas_valid, scd41_valid
        FROM sensor_readings ORDER BY id DESC LIMIT 1`).catch(() => null),
    readPresence(),
  ]);

  const qc = { pending: 0, verified: 0, rejected: 0 };
  for (const r of qcRows) qc[r.qc_status] = Number(r.n);

  const catMap = new Map(catRows.map((r) => [r.food_category, r]));
  const categories = ['meat', 'fruit', 'vegetable'].map((cat) => {
    const row = catMap.get(cat);
    const batches = Number(row?.batches ?? 0);
    const target = BATCH_TARGET[cat];
    return {
      category: cat,
      label: CATEGORY_LABEL[cat],
      batches,
      target,
      pct: Math.min(100, Math.round((batches / target) * 100)),
      samples: Number(row?.samples ?? 0),
      fresh: Number(row?.fresh ?? 0),
      sub_fresh: Number(row?.sub_fresh ?? 0),
      spoiled: Number(row?.spoiled ?? 0),
    };
  });

  const extras = ['blank', 'mixed']
    .filter((c) => catMap.has(c))
    .map((cat) => ({
      category: cat,
      label: CATEGORY_LABEL[cat],
      batches: Number(catMap.get(cat)?.batches ?? 0),
      samples: Number(catMap.get(cat)?.samples ?? 0),
    }));

  const levels = ['fresh', 'sub_fresh', 'spoiled', 'na'];
  const matrix = ['meat', 'fruit', 'vegetable'].map((cat) => {
    const counts = Object.fromEntries(levels.map((l) => [l, 0]));
    for (const row of matrixRows) {
      if (row.food_category === cat) counts[row.freshness_level] = Number(row.n);
    }
    return {
      category: cat,
      label: CATEGORY_LABEL[cat],
      counts,
      total: Object.values(counts).reduce((a, b) => a + b, 0),
    };
  });

  const splitCounts = { train: 0, val: 0, test: 0, unassigned: 0 };
  for (const r of splitRows) splitCounts[r.dataset_split] = Number(r.batches);

  res.json({
    ok: true,
    serverTime: Date.now(),
    stats: {
      totalBatches: Number(batchTotal?.n ?? 0),
      totalSamples: Number(sampleTotal?.n ?? 0),
      verifiedSamples: qc.verified,
      pendingSamples: qc.pending,
      rejectedSamples: qc.rejected,
      totalFrames: Number(frameTotal?.frames ?? 0),
      categories,
      extras,
      matrix,
      levels,
      splitCounts,
      batchTargetTotal: FOOD_TARGET_TOTAL,
      batchTotalForTarget: categories.reduce((a, c) => a + c.batches, 0),
    },
    device: presence,
    snapshot: snapshot || null,
  });
}));

export default router;
