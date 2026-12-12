/**
 * 样本特征计算（服务端唯一实现，写入 ds_samples 的预计算特征）。
 * 输入为归一化后的时序帧数组，输出即 features.csv 中的特征列。
 *
 * 设计原则（与项目 CLAUDE.md 一致）：绝不为缺失数据编造数值。
 *  - 未加热稳定 / 无有效 Rs 时，Rs 相关特征返回 null；
 *  - 无 baseline 段时 r0_gas_kohm 与 gas_ratio_min 返回 null；
 *  - CO2 通道缺失时 co2_* 返回 null。
 */

const PHASES = new Set(['baseline', 'exposure', 'recovery']);

export const FRAME_LIMITS = {
  maxFrames: 200000,
  maxFrameCountPerUpload: 200000,
};

export function num(v) {
  if (v === null || v === undefined || v === '') return null;
  const n = typeof v === 'number' ? v : Number(v);
  return Number.isFinite(n) ? n : null;
}

export function normPhase(v, fallback = 'exposure') {
  const s = String(v ?? '').trim().toLowerCase();
  return PHASES.has(s) ? s : fallback;
}

export function normBool(v) {
  if (v === true || v === 1) return 1;
  if (v === false || v === 0 || v === null || v === undefined) return 0;
  const s = String(v).trim().toLowerCase();
  return s === '1' || s === 'true' || s === 'yes' || s === 'y' ? 1 : 0;
}

const round = (v, digits = 6) => {
  if (v === null || !Number.isFinite(v)) return null;
  const f = 10 ** digits;
  return Math.round(v * f) / f;
};

export function mean(arr) {
  if (!arr.length) return null;
  let s = 0;
  for (const v of arr) s += v;
  return s / arr.length;
}

export function std(arr) {
  if (arr.length < 2) return 0;
  const m = mean(arr);
  let acc = 0;
  for (const v of arr) acc += (v - m) ** 2;
  return Math.sqrt(acc / (arr.length - 1));
}

/** 最小二乘斜率：points = [{x,y}]，返回 y/x 单位斜率 */
export function slope(points) {
  if (points.length < 2) return null;
  const n = points.length;
  let sx = 0;
  let sy = 0;
  let sxx = 0;
  let sxy = 0;
  for (const p of points) {
    sx += p.x;
    sy += p.y;
    sxx += p.x * p.x;
    sxy += p.x * p.y;
  }
  const denom = n * sxx - sx * sx;
  if (!Number.isFinite(denom) || Math.abs(denom) < 1e-12) return null;
  return (n * sxy - sx * sy) / denom;
}

/**
 * 绝对湿度（g/m³）。Magnus-Tetens 饱和水汽压 + 理想气体换算，
 * 与固件/上位机界面展示口径一致。
 */
export function absHumidityGm3(tempC, rhPct) {
  const t = num(tempC);
  const rh = num(rhPct);
  if (t === null || rh === null) return null;
  const es = 6.112 * Math.exp((17.67 * t) / (t + 243.5)); // 饱和水汽压 hPa
  const ah = (2.1674 * rh * es) / (273.15 + t);
  return round(ah, 4);
}

/** 把任意来源（上传 / CSV / JSONL / 库内 sensor_readings）的帧归一化 */
export function normalizeFrame(raw, index = 0) {
  const r = raw || {};
  const rel = num(r.rel_ms);
  const heatReported = r.heat_stable !== undefined && r.heat_stable !== null && r.heat_stable !== '';
  return {
    seq_idx: index,
    rel_ms: rel === null ? 0 : Math.max(0, Math.round(rel)),
    phase: normPhase(r.phase, 'exposure'),
    temp_c: num(r.temp_c),
    humidity_pct: num(r.humidity_pct),
    pressure_hpa: num(r.pressure_hpa),
    gas_kohm: num(r.gas_kohm),
    co2_ppm: num(r.co2_ppm) === null ? null : Math.round(num(r.co2_ppm)),
    scd41_temp_c: num(r.scd41_temp_c),
    scd41_humi_pct: num(r.scd41_humi_pct),
    nh3_kohm: num(r.nh3_kohm),
    heat_stable: normBool(r.heat_stable),
    /* 仅用于特征计算：区分「显式上报不稳定」与「旧版没上报该字段」。
     * 不写入 ds_sample_frames（insertFrames 按列名取值）。 */
    heat_stable_reported: heatReported,
    tm_steps: r.tm_steps === undefined || r.tm_steps === null ? null : r.tm_steps,
  };
}

export function normalizeFrames(list) {
  if (!Array.isArray(list)) return [];
  return list.map((f, i) => normalizeFrame(f, i));
}

/**
 * 核心：根据时序数组计算全部统计特征。
 * @returns {object} 直接可写入 ds_samples 的特征字段 + quality 诊断
 */
export function computeFeatures(frames) {
  const n = frames.length;
  const out = {
    frame_count: n,
    r0_gas_kohm: null,
    gas_kohm_mean: null,
    gas_kohm_min: null,
    gas_kohm_max: null,
    gas_kohm_std: null,
    gas_ratio_min: null,
    gas_slope: null,
    co2_ppm_mean: null,
    co2_ppm_max: null,
    co2_slope: null,
    temp_c_mean: null,
    humidity_pct_mean: null,
    pressure_hpa_mean: null,
    abs_humidity_gm3: null,
    heat_stable_ratio: null,
  };
  if (!n) return { ...out, quality: emptyQuality() };

  const phaseCount = { baseline: 0, exposure: 0, recovery: 0 };
  for (const f of frames) phaseCount[f.phase] += 1;

  const stable = frames.filter((f) => f.heat_stable === 1);
  const gasAll = frames.filter((f) => f.gas_kohm !== null && f.gas_kohm > 0);
  // 只有「整包都没上报 heat_stable」的旧数据才退回全部有效帧；
  // 显式 heat_stable=0 的不稳定帧不得参与 Rs 统计。
  const heatReported = frames.some((f) => f.heat_stable_reported !== false);
  const gasPool = gasAll.filter((f) => f.heat_stable === 1);
  const gasSource = gasPool.length ? gasPool : (heatReported ? [] : gasAll);
  const gasSeries = gasSource.map((f) => f.gas_kohm);

  if (gasSeries.length) {
    // 用循环求极值：单样本可达数十万帧，展开成 Math.min(...arr) 会爆调用栈
    let gasMin = gasSeries[0];
    let gasMax = gasSeries[0];
    for (let i = 1; i < gasSeries.length; i += 1) {
      const v = gasSeries[i];
      if (v < gasMin) gasMin = v;
      if (v > gasMax) gasMax = v;
    }
    out.gas_kohm_mean = round(mean(gasSeries));
    out.gas_kohm_min = round(gasMin);
    out.gas_kohm_max = round(gasMax);
    out.gas_kohm_std = round(std(gasSeries));
  }

  const baselineGas = gasSource
    .filter((f) => f.phase === 'baseline')
    .map((f) => f.gas_kohm);
  if (baselineGas.length >= 1) {
    out.r0_gas_kohm = round(mean(baselineGas));
    if (out.r0_gas_kohm && out.r0_gas_kohm > 0 && out.gas_kohm_min !== null) {
      out.gas_ratio_min = round(out.gas_kohm_min / out.r0_gas_kohm);
    }
  }

  // Rs 斜率：暴露段（kΩ/s）
  const exposureGas = gasSource.filter((f) => f.phase === 'exposure');
  if (exposureGas.length >= 2) {
    const t0 = exposureGas[0].rel_ms;
    const pts = exposureGas.map((f) => ({ x: (f.rel_ms - t0) / 1000, y: f.gas_kohm }));
    const s = slope(pts);
    out.gas_slope = s === null ? null : round(s, 6);
  }

  const co2All = frames.filter((f) => f.co2_ppm !== null);
  if (co2All.length) {
    const vals = co2All.map((f) => f.co2_ppm);
    let co2Max = vals[0];
    for (let i = 1; i < vals.length; i += 1) {
      if (vals[i] > co2Max) co2Max = vals[i];
    }
    out.co2_ppm_mean = round(mean(vals));
    out.co2_ppm_max = co2Max;
  }
  const exposureCo2 = frames.filter((f) => f.phase === 'exposure' && f.co2_ppm !== null);
  if (exposureCo2.length >= 2) {
    const t0 = exposureCo2[0].rel_ms;
    const pts = exposureCo2.map((f) => ({ x: (f.rel_ms - t0) / 1000, y: f.co2_ppm }));
    const s = slope(pts);
    out.co2_slope = s === null ? null : round(s, 6);
  }

  const temps = frames.map((f) => f.temp_c).filter((v) => v !== null);
  const hums = frames.map((f) => f.humidity_pct).filter((v) => v !== null);
  const press = frames.map((f) => f.pressure_hpa).filter((v) => v !== null);
  out.temp_c_mean = temps.length ? round(mean(temps), 4) : null;
  out.humidity_pct_mean = hums.length ? round(mean(hums), 4) : null;
  out.pressure_hpa_mean = press.length ? round(mean(press), 4) : null;
  out.abs_humidity_gm3 = absHumidityGm3(out.temp_c_mean, out.humidity_pct_mean);
  out.heat_stable_ratio = round(stable.length / n, 4);

  return {
    ...out,
    quality: {
      frames: n,
      phases: phaseCount,
      gas_valid_frames: gasAll.length,
      gas_stable_frames: gasPool.length,
      baseline_frames: baselineGas.length,
      exposure_gas_frames: exposureGas.length,
      co2_frames: co2All.length,
      heat_stable_ratio: out.heat_stable_ratio,
    },
  };
}

function emptyQuality() {
  return {
    frames: 0,
    phases: { baseline: 0, exposure: 0, recovery: 0 },
    gas_valid_frames: 0,
    gas_stable_frames: 0,
    baseline_frames: 0,
    exposure_gas_frames: 0,
    co2_frames: 0,
    heat_stable_ratio: null,
  };
}

/** 由时间戳标定阶段（未显式给 phase 时的兜底） */
export function assignPhaseByTime(frame, { baselineEndAt, exposureEndAt }) {
  if (frame.phase) return frame;
  const abs = frame.__absMs;
  if (!abs) return frame;
  let phase = 'exposure';
  if (baselineEndAt && abs <= baselineEndAt) phase = 'baseline';
  else if (exposureEndAt && abs > exposureEndAt) phase = 'recovery';
  return { ...frame, phase };
}
