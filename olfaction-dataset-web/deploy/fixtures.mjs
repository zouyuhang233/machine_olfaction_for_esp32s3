/**
 * 截图 / 演示用临时样例数据（明确标记 SHOT-），仅用于视觉验收，验收后必须清除。
 * 用法：node fixtures.mjs create | node fixtures.mjs clean
 */
import fs from 'node:fs';

const BASE = process.env.E2E_BASE || 'https://zouyuhang.online/olfaction/api';
const TOKEN = fs.readFileSync('/root/.olfaction-dataset-token', 'utf8').trim();
const STATE = '/tmp/olf-fixtures.json';

const H = { 'Content-Type': 'application/json', Accept: 'application/json', 'X-Dataset-Token': TOKEN };

async function call(method, path, body) {
  const res = await fetch(`${BASE}${path}`, {
    method,
    headers: H,
    body: body === undefined ? undefined : JSON.stringify(body),
  });
  const text = await res.text();
  const json = text ? JSON.parse(text) : null;
  if (!res.ok) throw new Error(`${method} ${path} -> ${res.status} ${text}`);
  return json;
}

const round = (v, d = 3) => Math.round(v * 10 ** d) / 10 ** d;

/** 生成一段带相位与自然波动的时序 */
function frames({ baseGas, dropRatio, co2Start, co2End, temp, hum, nBase = 12, nExp = 26, nRec = 10 }) {
  const out = [];
  let i = 0;
  const t0 = Date.now() - (nBase + nExp + nRec) * 1000;
  for (let k = 0; k < nBase; k += 1) {
    out.push({
      rel_ms: i * 1000, phase: 'baseline',
      temp_c: round(temp + Math.sin(k / 3) * 0.05), humidity_pct: round(hum + Math.cos(k / 4) * 0.2),
      pressure_hpa: 1013.2, gas_kohm: round(baseGas + Math.sin(k / 2) * 0.4),
      co2_ppm: Math.round(co2Start + k * 2), heat_stable: true,
    });
    i += 1;
  }
  const endGas = baseGas * dropRatio;
  for (let k = 0; k < nExp; k += 1) {
    const p = k / (nExp - 1);
    out.push({
      rel_ms: i * 1000, phase: 'exposure',
      temp_c: round(temp + p * 0.35), humidity_pct: round(hum + p * 1.1),
      pressure_hpa: 1013.2, gas_kohm: round(baseGas + (endGas - baseGas) * p + Math.sin(k) * 0.15),
      co2_ppm: Math.round(co2Start + (co2End - co2Start) * p), heat_stable: true,
    });
    i += 1;
  }
  for (let k = 0; k < nRec; k += 1) {
    out.push({
      rel_ms: i * 1000, phase: 'recovery',
      temp_c: round(temp + 0.35), humidity_pct: round(hum + 1.1),
      pressure_hpa: 1013.2, gas_kohm: round(endGas + k * (baseGas - endGas) * 0.04),
      co2_ppm: Math.round(co2End - k * 8), heat_stable: true,
    });
    i += 1;
  }
  return { frames: out, started_at: t0, ended_at: t0 + out.length * 1000 };
}

const PLAN = [
  {
    batch: { batch_code: 'SHOT-MEAT-BEEF', food_category: 'meat', food_sub_code: 'beef', food_sub_name: '牛肉', env_domain: 'fridge_4c', storage_temp_target_c: 4 },
    samples: [
      { freshness_level: 'fresh', edibility: 'edible', storage_hours: 6, sensory_score: 5, f: { baseGas: 52, dropRatio: 0.42, co2Start: 620, co2End: 880, temp: 4.2, hum: 77 } },
      { freshness_level: 'sub_fresh', edibility: 'eat_soon', storage_hours: 30, sensory_score: 3, f: { baseGas: 46, dropRatio: 0.55, co2Start: 700, co2End: 1450, temp: 4.4, hum: 79 } },
      { freshness_level: 'spoiled', edibility: 'inedible', storage_hours: 62, sensory_score: 1, f: { baseGas: 40, dropRatio: 0.68, co2Start: 900, co2End: 2600, temp: 4.6, hum: 82 } },
    ],
  },
  {
    batch: { batch_code: 'SHOT-FRUIT-APPLE', food_category: 'fruit', food_sub_code: 'apple', food_sub_name: '苹果', env_domain: 'room_25c', storage_temp_target_c: 25 },
    samples: [
      { freshness_level: 'fresh', edibility: 'edible', storage_hours: 3, sensory_score: 5, f: { baseGas: 44, dropRatio: 0.5, co2Start: 640, co2End: 1020, temp: 25.1, hum: 56 } },
      { freshness_level: 'sub_fresh', edibility: 'eat_soon', storage_hours: 96, sensory_score: 3, f: { baseGas: 38, dropRatio: 0.62, co2Start: 760, co2End: 1900, temp: 25.4, hum: 58 } },
    ],
  },
  {
    batch: { batch_code: 'SHOT-VEG-SPINACH', food_category: 'vegetable', food_sub_code: 'spinach', food_sub_name: '菠菜', env_domain: 'fridge_4c', storage_temp_target_c: 4 },
    samples: [
      { freshness_level: 'sub_fresh', edibility: 'eat_soon', storage_hours: 48, sensory_score: 2, f: { baseGas: 48, dropRatio: 0.7, co2Start: 820, co2End: 2100, temp: 4.3, hum: 85 } },
    ],
  },
];

async function create() {
  const state = { batchIds: [], sampleIds: [], versionIds: [] };
  for (const group of PLAN) {
    const b = await call('POST', '/batches', {
      ...group.batch,
      batch_code: `${group.batch.batch_code}-${Date.now().toString(36).toUpperCase()}`,
      origin_note: '视觉验收临时样例（SHOT），验收后清除',
    });
    state.batchIds.push(b.item.id);
    for (const s of group.samples) {
      const gen = frames(s.f);
      const up = await call('POST', '/samples/upload', {
        source_client: 'qt-host',
        device_id: 'Olfaction-ESP32',
        fw_version: 'shot-fixture',
        batch_id: b.item.id,
        freshness_level: s.freshness_level,
        edibility: s.edibility,
        storage_hours: s.storage_hours,
        sensory_score: s.sensory_score,
        note: '视觉验收临时样例（SHOT）',
        qc_status: 'verified',
        started_at: gen.started_at,
        ended_at: gen.ended_at,
        frames: gen.frames,
      });
      state.sampleIds.push(up.sample_id);
      console.log(`created sample ${up.sample_code} (${up.frame_count} frames) in ${b.item.batch_code}`);
    }
  }
  await call('POST', '/batches/auto-split', { train: 0.7, val: 0.15, test: 0.15, seed: 7 });
  fs.writeFileSync(STATE, JSON.stringify(state));
  console.log(`state=${STATE} batches=${state.batchIds.length} samples=${state.sampleIds.length}`);
}

async function clean() {
  let state = { batchIds: [], sampleIds: [], versionIds: [] };
  try { state = JSON.parse(fs.readFileSync(STATE, 'utf8')); } catch { /* ignore */ }
  for (const id of state.sampleIds) {
    try { await call('DELETE', `/samples/${id}`); } catch (e) { console.log(`sample ${id}: ${e.message}`); }
  }
  for (const id of state.batchIds) {
    try { await call('DELETE', `/batches/${id}?force=true`); } catch (e) { console.log(`batch ${id}: ${e.message}`); }
  }
  console.log('cleaned fixtures');
}

const cmd = process.argv[2];
if (cmd === 'create') await create();
else if (cmd === 'clean') await clean();
else console.log('用法: node fixtures.mjs create|clean');
