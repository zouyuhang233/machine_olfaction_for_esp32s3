/** 通用小工具：编码生成、参数校验、异步路由包装、CSV 序列化 */

export class HttpError extends Error {
  constructor(status, message, details) {
    super(message);
    this.status = status;
    this.details = details;
  }
}

export const badRequest = (msg, details) => new HttpError(400, msg, details);
export const notFound = (msg = '资源不存在') => new HttpError(404, msg);
export const conflict = (msg, details) => new HttpError(409, msg, details);

/** 包装 async 路由，异常统一交给 errorHandler */
export const wrap = (fn) => (req, res, next) => Promise.resolve(fn(req, res, next)).catch(next);

export const nowMs = () => Date.now();

const pad = (v, n = 2) => String(v).padStart(n, '0');

/** yyyymmddHHMMSS（本地时区无意义，统一用 UTC+8 可读性更好） */
export function stamp(ms = Date.now()) {
  const d = new Date(ms + 8 * 3600 * 1000);
  return (
    `${d.getUTCFullYear()}${pad(d.getUTCMonth() + 1)}${pad(d.getUTCDate())}` +
    `${pad(d.getUTCHours())}${pad(d.getUTCMinutes())}${pad(d.getUTCSeconds())}`
  );
}

export function randomCode(len = 4) {
  const alphabet = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789';
  let s = '';
  for (let i = 0; i < len; i += 1) s += alphabet[Math.floor(Math.random() * alphabet.length)];
  return s;
}

/** 批次编码：MEAT-BEEF-20261212-A1B2 */
export function buildBatchCode({ foodCategory, foodSubCode }) {
  const cat = String(foodCategory || 'mixed').toUpperCase();
  const sub = String(foodSubCode || 'GEN').toUpperCase().replace(/[^A-Z0-9]/g, '').slice(0, 12) || 'GEN';
  return `${cat}-${sub}-${stamp()}-${randomCode(2)}`;
}

/** 样本编码：<批次编码>-S-<时间戳>-<随机> */
export function buildSampleCode(batchCode) {
  return `${batchCode}-S-${stamp()}-${randomCode(3)}`;
}

export function toInt(v, def = null, { min = null, max = null } = {}) {
  const n = Number.parseInt(v, 10);
  if (!Number.isFinite(n)) return def;
  if (min !== null && n < min) return min;
  if (max !== null && n > max) return max;
  return n;
}

export function toNum(v, def = null) {
  if (v === null || v === undefined || v === '') return def;
  const n = Number(v);
  return Number.isFinite(n) ? n : def;
}

export function toBool01(v, def = 0) {
  if (v === true || v === 1 || v === '1' || v === 'true') return 1;
  if (v === false || v === 0 || v === '0' || v === 'false') return 0;
  return def;
}

export function clampStr(v, max) {
  if (v === null || v === undefined) return null;
  const s = String(v).trim();
  if (!s) return null;
  return s.length > max ? s.slice(0, max) : s;
}

export const FOOD_CATEGORIES = ['meat', 'fruit', 'vegetable', 'blank', 'mixed'];
export const ENV_DOMAINS = ['fridge_4c', 'room_25c', 'chamber', 'mixed_odor'];
export const SPLITS = ['train', 'val', 'test', 'unassigned'];
export const FRESHNESS_LEVELS = ['fresh', 'sub_fresh', 'spoiled', 'na'];
export const EDIBILITY = ['edible', 'eat_soon', 'inedible', 'na'];
export const QC_STATUS = ['pending', 'verified', 'rejected'];

export function oneOf(value, allowed, field, { required = false } = {}) {
  if (value === undefined || value === null || value === '') {
    if (required) throw badRequest(`缺少必填字段 ${field}`);
    return null;
  }
  const v = String(value).trim();
  if (!allowed.includes(v)) {
    throw badRequest(`${field} 取值非法：${v}（允许 ${allowed.join(' | ')}）`);
  }
  return v;
}

export function requireTime(value, field) {
  const n = toNum(value, null);
  if (n === null || n <= 0) throw badRequest(`缺少必填时间字段 ${field}（Unix ms）`);
  return Math.round(n);
}

/** JSON 列统一序列化；空值写 NULL */
export function jsonOrNull(v) {
  if (v === null || v === undefined) return null;
  if (typeof v === 'string') {
    const s = v.trim();
    if (!s) return null;
    try {
      JSON.parse(s);
      return s;
    } catch {
      return JSON.stringify(v);
    }
  }
  return JSON.stringify(v);
}

/** 读取 JSON 列（mysql2 可能返回字符串或已解析对象） */
export function parseJson(v, fallback = null) {
  if (v === null || v === undefined) return fallback;
  if (typeof v === 'object') return v;
  try {
    return JSON.parse(v);
  } catch {
    return fallback;
  }
}

/** RFC4180 CSV 单元转义 */
export function csvCell(v) {
  if (v === null || v === undefined) return '';
  const s = typeof v === 'object' ? JSON.stringify(v) : String(v);
  if (/[",\n\r]/.test(s)) return `"${s.replace(/"/g, '""')}"`;
  return s;
}

export function csvRow(cells) {
  return `${cells.map(csvCell).join(',')}\n`;
}

/** 极简 CSV 解析（支持引号内逗号/换行，支持 CRLF） */
export function parseCsv(text) {
  const rows = [];
  let row = [];
  let cell = '';
  let inQuotes = false;
  const src = String(text).replace(/^\uFEFF/, '');
  for (let i = 0; i < src.length; i += 1) {
    const ch = src[i];
    if (inQuotes) {
      if (ch === '"') {
        if (src[i + 1] === '"') {
          cell += '"';
          i += 1;
        } else {
          inQuotes = false;
        }
      } else {
        cell += ch;
      }
      continue;
    }
    if (ch === '"') {
      inQuotes = true;
    } else if (ch === ',') {
      row.push(cell);
      cell = '';
    } else if (ch === '\n') {
      row.push(cell);
      rows.push(row);
      row = [];
      cell = '';
    } else if (ch === '\r') {
      /* 忽略 CR，等待 LF */
    } else {
      cell += ch;
    }
  }
  if (cell.length || row.length) {
    row.push(cell);
    rows.push(row);
  }
  return rows.filter((r) => r.some((c) => String(c).trim() !== ''));
}

export function pick(obj, keys) {
  const out = {};
  for (const k of keys) if (obj[k] !== undefined) out[k] = obj[k];
  return out;
}
