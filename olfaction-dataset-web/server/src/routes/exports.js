import { Router } from 'express';
import { q } from '../db.js';
import { csvCell, parseJson, wrap } from '../util.js';
import { sampleFilter } from './versions.js';

const router = Router();

/** features.csv 的列顺序（与 README 中的特征说明一致） */
export const FEATURE_COLUMNS = [
  // 身份与归属
  'sample_code', 'batch_code', 'food_category', 'food_sub_code', 'food_sub_name', 'env_domain',
  'dataset_split', 'source_client', 'device_id', 'fw_version',
  // 标签
  'freshness_level', 'edibility', 'storage_hours', 'sensory_score', 'qc_status',
  // 采集条件
  'heater_profile', 'fan_pwm', 'started_at', 'ended_at', 'frame_count',
  // 预计算特征
  'r0_gas_kohm', 'gas_kohm_mean', 'gas_kohm_min', 'gas_kohm_max', 'gas_kohm_std',
  'gas_ratio_min', 'gas_slope',
  'co2_ppm_mean', 'co2_ppm_max', 'co2_slope',
  'temp_c_mean', 'humidity_pct_mean', 'pressure_hpa_mean', 'abs_humidity_gm3', 'heat_stable_ratio',
];

const SELECT_SQL = `
  SELECT s.id, s.sample_code, b.batch_code, b.food_category, b.food_sub_code, b.food_sub_name, b.env_domain,
         b.dataset_split, s.source_client, s.device_id, s.fw_version,
         s.freshness_level, s.edibility, s.storage_hours, s.sensory_score, s.qc_status,
         s.heater_profile, s.fan_pwm, s.started_at, s.ended_at, s.frame_count,
         s.r0_gas_kohm, s.gas_kohm_mean, s.gas_kohm_min, s.gas_kohm_max, s.gas_kohm_std,
         s.gas_ratio_min, s.gas_slope, s.co2_ppm_mean, s.co2_ppm_max, s.co2_slope,
         s.temp_c_mean, s.humidity_pct_mean, s.pressure_hpa_mean, s.abs_humidity_gm3,
         s.heat_stable_ratio, s.extra_features_json
  FROM ds_samples s JOIN ds_batches b ON b.id = s.batch_id
`;
function filenameStamp(prefix, ext) {
  const d = new Date(Date.now() + 8 * 3600 * 1000);
  const p = (v) => String(v).padStart(2, '0');
  return `${prefix}_${d.getUTCFullYear()}${p(d.getUTCMonth() + 1)}${p(d.getUTCDate())}-${p(d.getUTCHours())}${p(d.getUTCMinutes())}.${ext}`;
}

async function resolveSelection(req) {
  const filter = sampleFilter(req.query);
  const order = req.query.order === 'asc' ? 'ASC' : 'DESC';
  const rows = await q(`${SELECT_SQL} ${filter.whereSql} ORDER BY s.id ${order}`, filter.params);
  return { rows, filter };
}

/** GET /api/export/features.csv —— 算法训练扁平表（UTF-8 BOM，Excel 友好；含 TM 自动扩展列） */
router.get('/export/features.csv', wrap(async (req, res) => {
  const { rows } = await resolveSelection(req);
  res.setHeader('Content-Type', 'text/csv; charset=utf-8');
  res.setHeader('Content-Disposition', `attachment; filename="${filenameStamp('olfaction_features', 'csv')}"`);
  res.setHeader('Cache-Control', 'no-store');
  res.setHeader('X-Total-Samples', String(rows.length));
  res.write('\uFEFF');

  // 解析每行的多步温度调制摘要；若有 TM 样本则自动扩展对齐列，供机器学习直接读取
  let maxTmSteps = 0;
  const tmByRow = rows.map((row) => {
    const extra = parseJson(row.extra_features_json, null);
    const tm = extra && typeof extra === 'object' && extra.tm && Array.isArray(extra.tm.steps)
      ? extra.tm
      : null;
    if (tm && tm.steps.length > maxTmSteps) maxTmSteps = tm.steps.length;
    return tm;
  });

  const extraCols = [];
  if (maxTmSteps > 0) {
    extraCols.push('tm_step_count', 'tm_ratio_low_high_base', 'tm_ratio_low_high_exp', 'tm_ratio_shift');
    for (let i = 0; i < maxTmSteps; i += 1) {
      extraCols.push(
        `tm_s${i}_temp_c`, `tm_s${i}_r0`, `tm_s${i}_mean`, `tm_s${i}_min`,
        `tm_s${i}_ratio_min`, `tm_s${i}_slope`,
      );
    }
  }
  const allCols = [...FEATURE_COLUMNS, ...extraCols];
  res.write(`${allCols.join(',')}\n`);
  if (!rows.length) {
    res.end();
    return;
  }
  let buf = '';
  for (let rIdx = 0; rIdx < rows.length; rIdx += 1) {
    const row = rows[rIdx];
    const tm = tmByRow[rIdx];
    const baseCells = FEATURE_COLUMNS.map((c) => csvCell(row[c]));
    if (maxTmSteps > 0) {
      baseCells.push(
        csvCell(tm ? tm.step_count : null),
        csvCell(tm ? tm.ratio_low_high_base : null),
        csvCell(tm ? tm.ratio_low_high_exp : null),
        csvCell(tm ? tm.ratio_shift : null),
      );
      for (let i = 0; i < maxTmSteps; i += 1) {
        const s = tm?.steps?.[i] ?? null;
        baseCells.push(
          csvCell(s ? s.temp_c : null),
          csvCell(s ? s.r0 : null),
          csvCell(s ? s.mean : null),
          csvCell(s ? s.min : null),
          csvCell(s ? s.ratio_min : null),
          csvCell(s ? s.slope : null),
        );
      }
    }
    buf += baseCells.join(',');
    buf += '\n';
    if (buf.length > 256 * 1024) {
      res.write(buf);
      buf = '';
    }
  }
  if (buf) res.write(buf);
  res.end();
}));

/**
 * GET /api/export/timeseries.jsonl —— 完整原始时序 + 元数据
 * 每行一个样本（含 meta 与 frames），可直接被 PyTorch Dataset / pandas read_json 读取。
 */
router.get('/export/timeseries.jsonl', wrap(async (req, res) => {
  const { rows } = await resolveSelection(req);
  res.setHeader('Content-Type', 'application/x-ndjson; charset=utf-8');
  res.setHeader('Content-Disposition', `attachment; filename="${filenameStamp('olfaction_timeseries', 'jsonl')}"`);
  res.setHeader('Cache-Control', 'no-store');
  res.setHeader('X-Total-Samples', String(rows.length));

  // 空结果直接结束：既省一次查询，也避免拼出 IN () 这种非法 SQL
  if (!rows.length) {
    res.end();
    return;
  }

  // SELECT_SQL 已带 s.id：按 id 分块取帧，不再二次 IN 回查
  const rowById = new Map(rows.map((r) => [r.id, r]));
  const ids = rows.map((r) => r.id);
  const chunk = 60;
  for (let i = 0; i < ids.length; i += chunk) {
    const slice = ids.slice(i, i + chunk);
    const frames = await q(
      `SELECT sample_id, seq_idx, rel_ms, phase, temp_c, humidity_pct, pressure_hpa, gas_kohm,
              co2_ppm, scd41_temp_c, scd41_humi_pct, nh3_kohm, heat_stable, tm_steps_json
       FROM ds_sample_frames WHERE sample_id IN (${slice.map(() => '?').join(',')})
       ORDER BY sample_id ASC, seq_idx ASC`,
      slice,
    );
    const byId = new Map();
    for (const f of frames) {
      if (!byId.has(f.sample_id)) byId.set(f.sample_id, []);
      byId.get(f.sample_id).push({
        seq_idx: f.seq_idx,
        rel_ms: f.rel_ms,
        phase: f.phase,
        temp_c: f.temp_c,
        humidity_pct: f.humidity_pct,
        pressure_hpa: f.pressure_hpa,
        gas_kohm: f.gas_kohm,
        co2_ppm: f.co2_ppm,
        scd41_temp_c: f.scd41_temp_c,
        scd41_humi_pct: f.scd41_humi_pct,
        nh3_kohm: f.nh3_kohm,
        heat_stable: f.heat_stable,
        tm_steps: parseJson(f.tm_steps_json, null),
      });
    }
    let buf = '';
    for (const sid of slice) {
      const r = rowById.get(sid);
      const extra = parseJson(r.extra_features_json, null);
      const line = {
        type: 'sample',
        sample_id: sid,
        sample_code: r.sample_code,
        batch_code: r.batch_code,
        food_category: r.food_category,
        food_sub_code: r.food_sub_code,
        food_sub_name: r.food_sub_name,
        env_domain: r.env_domain,
        dataset_split: r.dataset_split,
        source_client: r.source_client,
        device_id: r.device_id,
        fw_version: r.fw_version,
        freshness_level: r.freshness_level,
        edibility: r.edibility,
        storage_hours: r.storage_hours,
        sensory_score: r.sensory_score,
        qc_status: r.qc_status,
        heater_profile: r.heater_profile,
        fan_pwm: r.fan_pwm,
        started_at: Number(r.started_at),
        ended_at: Number(r.ended_at),
        frame_count: r.frame_count,
        features: {
          r0_gas_kohm: r.r0_gas_kohm,
          gas_kohm_mean: r.gas_kohm_mean,
          gas_kohm_min: r.gas_kohm_min,
          gas_kohm_max: r.gas_kohm_max,
          gas_kohm_std: r.gas_kohm_std,
          gas_ratio_min: r.gas_ratio_min,
          gas_slope: r.gas_slope,
          co2_ppm_mean: r.co2_ppm_mean,
          co2_ppm_max: r.co2_ppm_max,
          co2_slope: r.co2_slope,
          temp_c_mean: r.temp_c_mean,
          humidity_pct_mean: r.humidity_pct_mean,
          pressure_hpa_mean: r.pressure_hpa_mean,
          abs_humidity_gm3: r.abs_humidity_gm3,
          heat_stable_ratio: r.heat_stable_ratio,
        },
        tm_summary: extra?.tm ?? null,
        frames: byId.get(sid) ?? [],
      };
      buf += `${JSON.stringify(line)}\n`;
    }
    res.write(buf);
  }
  res.end();
}));

/** GET /api/export/dataset-manifest.json —— 当前筛选的中文可读清单（论文附录用） */
router.get('/export/dataset-manifest.json', wrap(async (req, res) => {
  const { rows, filter } = await resolveSelection(req);
  const byCategory = {};
  const bySplit = {};
  for (const r of rows) {
    byCategory[r.food_category] = (byCategory[r.food_category] || 0) + 1;
    bySplit[r.dataset_split] = (bySplit[r.dataset_split] || 0) + 1;
  }
  res.json({
    ok: true,
    generatedAt: Date.now(),
    filter: filter.used,
    totalSamples: rows.length,
    totalFrames: rows.reduce((a, r) => a + Number(r.frame_count || 0), 0),
    byCategory,
    bySplit,
    samples: rows.map((r) => ({ sample_code: r.sample_code, batch_code: r.batch_code, split: r.dataset_split })),
  });
}));

export default router;
