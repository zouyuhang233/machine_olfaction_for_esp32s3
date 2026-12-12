/**
 * 端到端验收脚本（在服务器上运行，经公网 HTTPS 走完整链路）
 * 覆盖：建批次 → 上传时序 → 特征校验 → 波形接口 → 审核 → 切分 → 冻结版本 → 导出 → 清理
 * 只使用明确标记 TEST- 的测试数据，结束后全部清除。
 */
import fs from 'node:fs';

const BASE = process.env.E2E_BASE || 'https://zouyuhang.online/olfaction/api';
const TOKEN = fs.readFileSync('/root/.olfaction-dataset-token', 'utf8').trim();
const TS = Date.now().toString(36).toUpperCase();

let pass = 0;
const failures = [];

function ok(name, cond, detail) {
  if (cond) {
    pass += 1;
    console.log(`PASS  ${name}${detail ? `  ${detail}` : ''}`);
  } else {
    failures.push(name);
    console.log(`FAIL  ${name}${detail ? `  ${detail}` : ''}`);
  }
}

const H = { 'Content-Type': 'application/json', Accept: 'application/json' };

async function req(method, path, body, { auth = false, raw = false } = {}) {
  const headers = { ...H };
  if (auth) headers['X-Dataset-Token'] = TOKEN;
  const res = await fetch(`${BASE}${path}`, {
    method,
    headers,
    body: body === undefined ? undefined : JSON.stringify(body),
  });
  const text = await res.text();
  if (raw) return { status: res.status, text, headers: res.headers };
  let json = null;
  try { json = text ? JSON.parse(text) : null; } catch { json = { raw: text }; }
  return { status: res.status, json, headers: res.headers, text };
}

/** 原始字节（校验 UTF-8 BOM 用；fetch().text() 会自动吞掉 BOM） */
async function reqBytes(path) {
  const res = await fetch(`${BASE}${path}`);
  const buf = Buffer.from(await res.arrayBuffer());
  return { status: res.status, buf, headers: res.headers };
}

function round(v, d = 4) { return v === null || v === undefined ? null : Math.round(v * 10 ** d) / 10 ** d; }

/** 构造一段确定性的测试时序：基线 10 帧 / 暴露 20 帧 / 恢复 10 帧 */
function buildFrames(startedAt) {
  const frames = [];
  const push = (i, phase, gas, co2, temp, hum) => {
    frames.push({
      rel_ms: i * 1000,
      phase,
      temp_c: temp,
      humidity_pct: hum,
      pressure_hpa: 1013.25,
      gas_kohm: gas,
      co2_ppm: co2,
      scd41_temp_c: temp + 0.4,
      scd41_humi_pct: hum - 1.2,
      nh3_kohm: null,
      heat_stable: true,
      tm_steps: null,
    });
  };
  for (let i = 0; i < 10; i += 1) push(i, 'baseline', 50, 620 + i, 4.2, 78.1);
  for (let i = 0; i < 20; i += 1) {
    push(10 + i, 'exposure', round(48 - i * 0.9, 3), 640 + i * 40, 4.3 + i * 0.01, 78.6);
  }
  for (let i = 0; i < 10; i += 1) push(30 + i, 'recovery', round(30 + i * 1.2, 3), 1420 - i * 30, 4.4, 79.2);
  return { frames, startedAt, endedAt: startedAt + frames.length * 1000 };
}

const created = { batchIds: [], sampleIds: [], versionIds: [], versionTags: [] };

async function main() {
  console.log(`== E2E @ ${BASE} ==`);

  // 0) ping / 鉴权
  const ping = await req('GET', '/ping');
  ok('ping 200 + dbReady', ping.status === 200 && ping.json?.dbReady === true, `status=${ping.status}`);
  ok('ping 无令牌 authOk=false', ping.json?.authOk === false);
  const pingAuth = await req('GET', '/ping', undefined, { auth: true });
  ok('ping 携带令牌 authOk=true', pingAuth.json?.authOk === true);

  const unauth = await req('POST', '/batches', { food_category: 'meat' });
  ok('写接口无令牌返回 401/503', unauth.status === 401 || unauth.status === 503, `status=${unauth.status}`);

  // 1) 建测试批次
  const batchCode = `TEST-E2E-${TS}`;
  const b = await req('POST', '/batches', {
    batch_code: batchCode,
    food_category: 'meat',
    food_sub_code: 'beef',
    food_sub_name: '牛肉(测试)',
    env_domain: 'fridge_4c',
    storage_temp_target_c: 4,
    weight_g: 250,
    container_type: 'sealed_box',
    origin_note: '端到端自测数据，验收后删除',
  }, { auth: true });
  ok('创建批次 201', b.status === 201 && b.json?.ok === true, `status=${b.status} ${b.json?.error ?? ''}`);
  const batchId = b.json?.item?.id;
  if (!batchId) throw new Error('批次创建失败，无法继续');
  created.batchIds.push(batchId);

  // 2) 上传时序样本
  const payload = buildFrames(Date.now() - 40000);
  const up = await req('POST', '/samples/upload', {
    source_client: 'qt-host',
    device_id: 'Olfaction-ESP32',
    fw_version: `e2e-${TS}`,
    batch_id: batchId,
    freshness_level: 'fresh',
    edibility: 'edible',
    storage_hours: 12.5,
    sensory_score: 5,
    heater_profile: 'fixed_300c_100ms',
    fan_pwm: 50,
    note: `E2E 自测 ${TS}`,
    started_at: payload.startedAt,
    ended_at: payload.endedAt,
    frames: payload.frames,
  }, { auth: true });
  ok('上传样本 201', up.status === 201 && up.json?.ok === true, `status=${up.status} ${up.json?.error ?? ''}`);
  const sampleId = up.json?.sample_id;
  const sampleCode = up.json?.sample_code;
  if (!sampleId) throw new Error(`上传失败: ${JSON.stringify(up.json)}`);
  created.sampleIds.push(sampleId);

  const f = up.json?.features ?? {};
  ok('样本编码包含批次编码', typeof sampleCode === 'string' && sampleCode.startsWith(batchCode), `code=${sampleCode}`);
  ok('帧数 = 40', f.frame_count === 40, `frame_count=${f.frame_count}`);
  ok('R0 ≈ 50 kΩ（基线均值）', Math.abs((f.r0_gas_kohm ?? 0) - 50) < 1e-6, `r0=${f.r0_gas_kohm}`);
  ok('Rs 均值 ∈ (30,50)', (f.gas_kohm_mean ?? 0) > 30 && (f.gas_kohm_mean ?? 0) < 50, `mean=${f.gas_kohm_mean}`);
  ok('Rs 最小 = 30.0（恢复段首帧）', Math.abs((f.gas_kohm_min ?? 0) - 30) < 1e-6, `min=${f.gas_kohm_min}`);
  ok('Rs/R0 min ≈ 0.600', Math.abs((f.gas_ratio_min ?? 0) - 0.6) < 1e-6, `ratio=${f.gas_ratio_min}`);
  ok('Rs 斜率 < 0 ≈ -0.9 kΩ/s', f.gas_slope !== null && f.gas_slope < 0 && Math.abs(f.gas_slope + 0.9) < 1e-3, `slope=${f.gas_slope}`);
  ok('CO₂ 斜率 > 0 ≈ 40 ppm/s', (f.co2_slope ?? 0) > 39 && (f.co2_slope ?? 0) < 41, `co2_slope=${f.co2_slope}`);
  ok('CO₂ 均值/峰值正确', (f.co2_ppm_max ?? 0) === 1420, `max=${f.co2_ppm_max} mean=${f.co2_ppm_mean}`);
  ok('绝对湿度 ≈ 5.12 g/m³（T̄≈4.35℃, RH̄≈78.7%）', Math.abs((f.abs_humidity_gm3 ?? 0) - 5.12) < 0.05, `ah=${f.abs_humidity_gm3}`);
  ok('加热稳定占比 = 1', f.heat_stable_ratio === 1, `ratio=${f.heat_stable_ratio}`);
  ok('相位切分 10/20/10', JSON.stringify(f.quality?.phases) === JSON.stringify({ baseline: 10, exposure: 20, recovery: 10 }), JSON.stringify(f.quality?.phases));

  // 3) 波形接口
  const detail = await req('GET', `/samples/${sampleId}`);
  ok('样本详情 200', detail.status === 200);
  ok('详情含 40 帧且按 seq 排序', Array.isArray(detail.json?.frames) && detail.json.frames.length === 40
    && detail.json.frames[0].seq_idx === 0 && detail.json.frames[39].seq_idx === 39);
  ok('首帧为 baseline', detail.json?.frames?.[0]?.phase === 'baseline');
  ok('第 20 帧为 exposure', detail.json?.frames?.[20]?.phase === 'exposure');
  ok('末帧为 recovery', detail.json?.frames?.[39]?.phase === 'recovery');

  // 4) 审核 + 列表筛选
  const pt = await req('PATCH', `/samples/${sampleId}`, { qc_status: 'verified' }, { auth: true });
  ok('PATCH 质检通过 200', pt.status === 200 && pt.json?.item?.qc_status === 'verified');
  const list = await req('GET', '/samples?qc_status=verified&pageSize=5');
  ok('verifed 列表命中测试样本', list.json?.items?.some((x) => x.id === sampleId), `total=${list.json?.total}`);
  const filtered = await req('GET', `/samples?batch_id=${batchId}&category=meat`);
  ok('批次+大类筛选命中', filtered.json?.total >= 1, `total=${filtered.json?.total}`);

  // 5) 统计接口
  const ov = await req('GET', '/overview');
  ok('overview 200', ov.status === 200 && ov.json?.ok === true);
  ok('overview 矩阵肉×fresh ≥ 1', (ov.json?.stats?.matrix?.[0]?.counts?.fresh ?? 0) >= 1,
    `matrix=${JSON.stringify(ov.json?.stats?.matrix?.[0]?.counts)}`);
  ok('overview 设备态为布尔', typeof ov.json?.device?.online === 'boolean', `online=${ov.json?.device?.online}`);
  ok('overview 快照存在', Boolean(ov.json?.snapshot), `snapshot_id=${ov.json?.snapshot?.id}`);

  const an = await req('GET', '/analytics');
  ok('analytics 200 且散点非空', an.status === 200 && (an.json?.scatter?.length ?? 0) >= 1, `scatter=${an.json?.scatter?.length}`);
  ok('analytics Rs 箱线含 fresh', Boolean(an.json?.rsByLevel?.fresh), JSON.stringify(an.json?.rsByLevel?.fresh));

  // 6) 分层切分
  const split = await req('POST', '/batches/auto-split', { train: 0.7, val: 0.15, test: 0.15, seed: 42 }, { auth: true });
  ok('auto-split 200', split.status === 200 && split.json?.ok === true, `updated=${split.json?.updated} seed=${split.json?.seed}`);
  const bAfter = await req('GET', `/batches/${batchId}`);
  ok('批次 split 已写入', ['train', 'val', 'test'].includes(bAfter.json?.item?.dataset_split), `split=${bAfter.json?.item?.dataset_split}`);

  // 7) 冻结版本
  const vTag = `TEST-V-${TS}`;
  const ver = await req('POST', '/versions', { version_tag: vTag, description: 'E2E 自测版本', qc_status: 'verified' }, { auth: true });
  ok('冻结版本 201', ver.status === 201 && ver.json?.ok === true, `status=${ver.status} ${ver.json?.error ?? ''}`);
  if (ver.json?.item?.id) { created.versionIds.push(ver.json.item.id); created.versionTags.push(vTag); }
  ok('版本样本数 ≥ 1', (ver.json?.item?.total_samples ?? 0) >= 1, `samples=${ver.json?.item?.total_samples}`);
  ok('版本 sha256 为 64 位', /^[a-f0-9]{64}$/.test(ver.json?.item?.sha256_manifest ?? ''), ver.json?.item?.sha256_manifest);
  ok('版本 split 计数一致', (ver.json?.item?.train_count ?? 0) + (ver.json?.item?.val_count ?? 0) + (ver.json?.item?.test_count ?? 0) === (ver.json?.item?.total_samples ?? -1));

  const vList = await req('GET', '/versions');
  ok('版本列表包含新版本', vList.json?.items?.some((v) => v.version_tag === vTag));

  // 8) 导出（BOM 用原始字节校验）
  const csv = await req('GET', '/export/features.csv?qc_status=verified', undefined, { raw: true });
  const csvText = csv.text ?? '';
  const csvBytes = await reqBytes('/export/features.csv?qc_status=verified');
  const hasBom = csvBytes.buf[0] === 0xEF && csvBytes.buf[1] === 0xBB && csvBytes.buf[2] === 0xBF;
  ok('features.csv 200 + UTF-8 BOM', csv.status === 200 && hasBom, `status=${csv.status} head=${csvBytes.buf.subarray(0, 3).toString('hex')}`);
  const lines = csvText.replace(/^\uFEFF/, '').trim().split('\n');
  ok('features.csv 含表头与样本行', lines.length >= 2 && lines[0].includes('sample_code') && lines.some((l) => l.includes(sampleCode)),
    `rows=${lines.length - 1}`);
  ok('features.csv 行内字段数一致', lines.every((l) => l.split(',').length === lines[0].split(',').length), `cols=${lines[0].split(',').length}`);

  const jsonl = await req('GET', '/export/timeseries.jsonl?qc_status=verified', undefined, { raw: true });
  const jlines = (jsonl.text ?? '').trim().split('\n').filter(Boolean);
  let parsed = null;
  try { parsed = JSON.parse(jlines.find((l) => l.includes(sampleCode)) ?? jlines[0]); } catch { parsed = null; }
  ok('timeseries.jsonl 可解析', jsonl.status === 200 && parsed !== null, `status=${jsonl.status} lines=${jlines.length}`);
  ok('jsonl 帧数与样本一致', (parsed?.frames?.length ?? 1) === 40, `frames=${parsed?.frames?.length}`);
  ok('jsonl 含 features 与 split', Boolean(parsed?.features) && typeof parsed?.dataset_split === 'string');

  const manifest = await req('GET', '/export/dataset-manifest.json?qc_status=verified');
  ok('manifest 200', manifest.status === 200 && manifest.json?.ok === true, `samples=${manifest.json?.totalSamples}`);

  // 9) 导入（CSV 路径）
  const csvIn = [
    'rel_ms,temp_c,humidity_pct,pressure_hpa,gas_kohm,co2_ppm,heat_stable,phase',
    '0,4.1,77.5,1013.1,55.0,600,1,baseline',
    '1000,4.1,77.6,1013.1,54.2,610,1,baseline',
    '2000,4.2,77.8,1013.1,45.0,700,1,exposure',
    '3000,4.2,77.9,1013.1,41.0,820,1,exposure',
    '4000,4.2,78.0,1013.1,38.5,900,0,exposure',
  ].join('\n');
  const imp = await req('POST', '/samples/import', {
    filename: `e2e-${TS}.csv`,
    content: csvIn,
    batch_id: batchId,
    source_client: 'csv-import',
    freshness_level: 'sub_fresh',
    edibility: 'eat_soon',
    note: `E2E CSV 导入 ${TS}`,
  }, { auth: true });
  ok('CSV 导入 201', imp.status === 201 && imp.json?.ok === true, `status=${imp.status} ${imp.json?.error ?? ''}`);
  if (imp.json?.sample_id) created.sampleIds.push(imp.json.sample_id);
  ok('CSV 导入帧数 = 5', imp.json?.frame_count === 5, `frame_count=${imp.json?.frame_count}`);
  ok('CSV 导入 R0 ≈ 54.6', Math.abs((imp.json?.features?.r0_gas_kohm ?? 0) - 54.6) < 1e-6, `r0=${imp.json?.features?.r0_gas_kohm}`);
  ok('CSV 导入 heat_stable_ratio = 0.8', imp.json?.features?.heat_stable_ratio === 0.8, `ratio=${imp.json?.features?.heat_stable_ratio}`);

  // 10) 清理（API）
  for (const sid of created.sampleIds) {
    const del = await req('DELETE', `/samples/${sid}`, undefined, { auth: true });
    ok(`删除样本 #${sid}`, del.status === 200, `status=${del.status}`);
  }
  const delBatch = await req('DELETE', `/batches/${batchId}?force=true`, undefined, { auth: true });
  ok('删除测试批次（级联）', delBatch.status === 200, `status=${delBatch.status} frames=${delBatch.json?.deleted?.frames}`);

  const afterDel = await req('GET', `/samples?batch_id=${batchId}`);
  ok('清理后样本为 0', afterDel.json?.total === 0, `total=${afterDel.json?.total}`);

  console.log(`\n== RESULT: ${pass} passed, ${failures.length} failed ==`);
  if (failures.length) {
    console.log(`FAILED: ${failures.join(' | ')}`);
    process.exitCode = 1;
  }
  // 输出待清理的版本信息（由外层脚本用 SQL 删除）
  fs.writeFileSync('/tmp/olf-e2e-cleanup.json', JSON.stringify(created));
}

main().catch((err) => {
  console.error('E2E 异常:', err);
  fs.writeFileSync('/tmp/olf-e2e-cleanup.json', JSON.stringify(created));
  process.exitCode = 1;
});
