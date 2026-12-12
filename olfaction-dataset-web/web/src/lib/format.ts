import type { EnvDomain, FoodCategory, Freshness, QcStatus, Split } from './types';

export const CATEGORY_LABEL: Record<FoodCategory, string> = {
  meat: '肉类',
  fruit: '水果',
  vegetable: '蔬菜',
  blank: '空白对照',
  mixed: '混合',
};

export const CATEGORY_EN: Record<FoodCategory, string> = {
  meat: 'MEAT',
  fruit: 'FRUIT',
  vegetable: 'VEG',
  blank: 'BLANK',
  mixed: 'MIXED',
};

export const FRESHNESS_LABEL: Record<Freshness, string> = {
  fresh: '新鲜',
  sub_fresh: '次新鲜',
  spoiled: '腐败',
  na: '未标注',
};

export const FRESHNESS_EN: Record<Freshness, string> = {
  fresh: 'FRESH',
  sub_fresh: 'SUB',
  spoiled: 'SPOILED',
  na: 'N/A',
};

export const ENV_LABEL: Record<EnvDomain, string> = {
  fridge_4c: '冰箱 4℃',
  room_25c: '室温 25℃',
  chamber: '恒温腔',
  mixed_odor: '混合气味',
};

export const SPLIT_LABEL: Record<Split, string> = {
  train: '训练集',
  val: '验证集',
  test: '测试集',
  unassigned: '未分配',
};

export const QC_LABEL: Record<QcStatus, string> = {
  pending: '待审核',
  verified: '已通过',
  rejected: '已剔除',
};

/** Tailwind 语义色（与 index.css 的 --c-* 对齐） */
export const FRESHNESS_TONE: Record<Freshness, string> = {
  fresh: 'text-emerald border-emerald/30 bg-emerald/10',
  sub_fresh: 'text-amber border-amber/30 bg-amber/10',
  spoiled: 'text-rose border-rose/30 bg-rose/10',
  na: 'text-muted border-line/15 bg-line/5',
};

export const QC_TONE: Record<QcStatus, string> = {
  pending: 'text-amber border-amber/30 bg-amber/10',
  verified: 'text-emerald border-emerald/30 bg-emerald/10',
  rejected: 'text-rose border-rose/30 bg-rose/10',
};

export const SPLIT_TONE: Record<Split, string> = {
  train: 'text-cyan border-cyan/30 bg-cyan/10',
  val: 'text-violet border-violet/30 bg-violet/10',
  test: 'text-amber border-amber/30 bg-amber/10',
  unassigned: 'text-faint border-line/15 bg-line/5',
};

export const PHASE_LABEL: Record<string, string> = {
  baseline: '基线',
  exposure: '暴露',
  recovery: '恢复',
};

export function fmtNum(v: number | null | undefined, digits = 1): string {
  if (v === null || v === undefined || !Number.isFinite(Number(v))) return '--';
  return Number(v).toFixed(digits);
}

export function fmtInt(v: number | null | undefined): string {
  if (v === null || v === undefined || !Number.isFinite(Number(v))) return '--';
  return Math.round(Number(v)).toLocaleString('en-US');
}

export function fmtPct(v: number | null | undefined, digits = 0): string {
  if (v === null || v === undefined || !Number.isFinite(Number(v))) return '--';
  return `${(Number(v) * (Number(v) <= 1 ? 100 : 1)).toFixed(digits)}%`;
}

const pad = (n: number) => String(n).padStart(2, '0');

export function fmtTime(ms: number | null | undefined, withDate = true): string {
  if (!ms) return '--';
  const d = new Date(Number(ms));
  if (Number.isNaN(d.getTime())) return '--';
  const time = `${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
  if (!withDate) return time;
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${time}`;
}

export function fmtDate(ms: number | null | undefined): string {
  if (!ms) return '--';
  const d = new Date(Number(ms));
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}`;
}

export function fmtRel(ms: number | null | undefined): string {
  if (!ms) return '--';
  const delta = Date.now() - Number(ms);
  if (delta < -60000) return '刚刚';
  if (delta < 60000) return `${Math.max(0, Math.round(delta / 1000))} 秒前`;
  if (delta < 3600000) return `${Math.round(delta / 60000)} 分钟前`;
  if (delta < 86400000) return `${Math.round(delta / 3600000)} 小时前`;
  return `${Math.round(delta / 86400000)} 天前`;
}

export function fmtDuration(startMs: number, endMs: number): string {
  const s = Math.max(0, Math.round((endMs - startMs) / 1000));
  if (s < 60) return `${s}s`;
  const m = Math.floor(s / 60);
  return `${m}m${String(s % 60).padStart(2, '0')}s`;
}

export function shortCode(code: string, head = 18): string {
  if (!code) return '--';
  return code.length > head ? `${code.slice(0, head)}…` : code;
}

/** 中间省略：编码前后缀都能看到，避免多条样本被截成同样文本 */
export function middleCode(code: string, max = 30): string {
  if (!code) return '--';
  if (code.length <= max) return code;
  const head = Math.ceil((max - 1) / 2);
  const tail = max - 1 - head;
  return `${code.slice(0, head)}…${code.slice(-tail)}`;
}
