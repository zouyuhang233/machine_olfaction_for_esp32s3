import type { EnvDomain, FoodCategory, Freshness, QcStatus, Split, TmSummary } from './types';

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

export const EDIBILITY_LABEL: Record<string, string> = {
  edible: '可食用',
  eat_soon: '尽快食用',
  inedible: '不可食用',
  na: '不适用',
};

export const FRESHNESS_EN: Record<Freshness, string> = {
  fresh: 'FRESH',
  sub_fresh: 'SUB',
  spoiled: 'SPOILED',
  na: 'N/A',
};

export const ENV_LABEL: Record<EnvDomain, string> = {
  fridge_4c: '冰箱存储',
  room_25c: '常温存储',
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

/** Tailwind 语义色（极简克制：以中性灰阶为主，仅用小圆点与极淡语义色表达状态） */
export const FRESHNESS_TONE: Record<Freshness, string> = {
  fresh: 'text-emerald border-emerald/20 bg-emerald/[0.06]',
  sub_fresh: 'text-amber border-amber/20 bg-amber/[0.06]',
  spoiled: 'text-rose border-rose/20 bg-rose/[0.06]',
  na: 'text-muted border-line/[0.08] bg-line/[0.03]',
};

export const QC_TONE: Record<QcStatus, string> = {
  pending: 'text-ink/85 border-line/[0.1] bg-line/[0.03]',
  verified: 'text-ink/85 border-line/[0.1] bg-line/[0.03]',
  rejected: 'text-ink/85 border-line/[0.1] bg-line/[0.03]',
};

export const QC_DOT: Record<QcStatus, string> = {
  pending: 'bg-amber',
  verified: 'bg-emerald',
  rejected: 'bg-rose',
};

export const SPLIT_TONE: Record<Split, string> = {
  train: 'text-muted border-line/[0.09] bg-line/[0.03]',
  val: 'text-muted border-line/[0.09] bg-line/[0.03]',
  test: 'text-muted border-line/[0.09] bg-line/[0.03]',
  unassigned: 'text-faint border-line/[0.07] bg-transparent',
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
  if (Number.isNaN(d.getTime())) return '--';
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}`;
}

/** 中文年月日（可选附带时分）：2026年12月19日 / 2026年12月19日 21:37 */
export function fmtDateCn(ms: number | null | undefined, withTime = false): string {
  if (!ms) return '--';
  const d = new Date(Number(ms));
  if (Number.isNaN(d.getTime())) return '--';
  const datePart = `${d.getFullYear()}年${pad(d.getMonth() + 1)}月${pad(d.getDate())}日`;
  if (!withTime) return datePart;
  return `${datePart} ${pad(d.getHours())}:${pad(d.getMinutes())}`;
}

/** 紧凑年月日+时分：2026-12-19 21:37 */
export function fmtDateTimeShort(ms: number | null | undefined): string {
  if (!ms) return '--';
  const d = new Date(Number(ms));
  if (Number.isNaN(d.getTime())) return '--';
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}`;
}

/** 剥离批次 origin_note 中自动写入的「环境：...」段，返回用户自定义备注正文 */
export function extractBatchCustomNote(originNote: string | null | undefined): string {
  if (!originNote) return '';
  const parts = originNote
    .split(/[；;\n]+/)
    .map((p) => p.trim())
    .filter((p) => p && !/^环境[：:]/.test(p));
  return parts.join('；');
}

/** 保留批次 origin_note 中原有的「环境：...」段，并合并新的用户自定义备注 */
export function mergeBatchOriginNote(existingOriginNote: string | null | undefined, nextCustomNote: string): string {
  const envMatch = (existingOriginNote || '').match(/环境[：:]\s*[^；;\n]+/);
  const parts: string[] = [];
  const clean = nextCustomNote.trim();
  if (clean) parts.push(clean);
  if (envMatch && envMatch[0].trim()) parts.push(envMatch[0].trim());
  return parts.join('；');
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

/** 存放时长友好展示：>=24h 自动转为天（如 480h -> 20天，36h -> 1.5天），<24h 显示小时 */
export function fmtStorageHours(hours: number | null | undefined): string {
  if (hours === null || hours === undefined || !Number.isFinite(Number(hours))) return '';
  const h = Number(hours);
  if (h >= 24) {
    const d = h / 24;
    return `${Number.isInteger(d) ? d : d.toFixed(1)} 天`;
  }
  return `${Number.isInteger(h) ? h : h.toFixed(1)} h`;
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

/**
 * 优先呈现批次的真实环境温湿度：
 *   1. origin_note 中记录的「环境：实测 19.5℃ / 71.1%RH」或自定义环境原文；
 *   2. 其次是 storage_temp_target_c（如 常温存储 19.5℃ / 冰箱存储 4.0℃）；
 *   3. 都没有时回退到存储环境名称（冰箱存储 / 常温存储）。
 */
export function formatBatchEnv(input: {
  env_domain?: EnvDomain | null;
  storage_temp_target_c?: number | null;
  origin_note?: string | null;
  batch_origin_note?: string | null;
}): string {
  const note = input.origin_note ?? input.batch_origin_note ?? '';
  if (note) {
    const m = note.match(/环境[：:]\s*([^；;\n]+)/);
    if (m && m[1]?.trim()) return m[1].trim();
  }
  const base = input.env_domain ? ENV_LABEL[input.env_domain] : '';
  if (input.storage_temp_target_c !== null && input.storage_temp_target_c !== undefined
      && Number.isFinite(Number(input.storage_temp_target_c))) {
    const t = Number(input.storage_temp_target_c).toFixed(1);
    return base ? `${base} ${t}℃` : `${t}℃`;
  }
  return base || '未标注环境';
}

/** 提取样本 extra_features_json 中的多阶段 / 单阶段录制元数据 */
export function extractRecordMeta(extra: unknown): {
  mode: 'single' | 'three' | 'multi' | null;
  stages: {
    name: string;
    phase: 'baseline' | 'exposure' | 'recovery';
    start_ms: number;
    end_ms: number;
    frames?: number;
  }[];
} {
  let obj: Record<string, unknown> | null = null;
  if (typeof extra === 'string') {
    try {
      const parsed = JSON.parse(extra);
      if (parsed && typeof parsed === 'object') obj = parsed as Record<string, unknown>;
    } catch {
      /* ignore */
    }
  } else if (extra && typeof extra === 'object') {
    obj = extra as Record<string, unknown>;
  }
  if (!obj) return { mode: null, stages: [] };

  const rawMode = String(obj.record_mode ?? '');
  const mode = rawMode === 'single' || rawMode === 'three' || rawMode === 'multi' ? rawMode : null;
  const rawStages = Array.isArray(obj.stages) ? obj.stages : [];
  const stages = rawStages
    .map((item) => {
      if (!item || typeof item !== 'object') return null;
      const r = item as Record<string, unknown>;
      const ph = r.phase === 'baseline' || r.phase === 'recovery' ? r.phase : 'exposure';
      const startMs = Number(r.start_ms);
      const endMs = Number(r.end_ms);
      if (!Number.isFinite(startMs) || !Number.isFinite(endMs)) return null;
      return {
        name: String(r.name || PHASE_LABEL[ph] || ph),
        phase: ph as 'baseline' | 'exposure' | 'recovery',
        start_ms: startMs,
        end_ms: endMs,
        frames: Number.isFinite(Number(r.frames)) ? Number(r.frames) : undefined,
      };
    })
    .filter((x): x is NonNullable<typeof x> => x !== null);
  return { mode, stages };
}

/** 提取样本 extra_features_json 中的实测照片数组 */
export function extractSamplePhotos(extra: unknown): {
  id: string;
  filename: string;
  orig_name?: string;
  url: string;
  mime: string;
  size: number;
  caption?: string | null;
  uploaded_at: number;
}[] {
  let obj: Record<string, unknown> | null = null;
  if (typeof extra === 'string') {
    try {
      const parsed = JSON.parse(extra);
      if (parsed && typeof parsed === 'object') obj = parsed as Record<string, unknown>;
    } catch {
      /* ignore */
    }
  } else if (extra && typeof extra === 'object') {
    obj = extra as Record<string, unknown>;
  }
  if (!obj || !Array.isArray(obj.photos)) return [];
  return obj.photos.filter(
    (p): p is {
      id: string;
      filename: string;
      orig_name?: string;
      url: string;
      mime: string;
      size: number;
      caption?: string | null;
      uploaded_at: number;
    } => Boolean(p && typeof p === 'object' && typeof (p as { id?: unknown }).id === 'string' && typeof (p as { url?: unknown }).url === 'string'),
  );
}

/** 提取样本 extra_features_json 中的原始 CSV 附件数组 */
export function extractSampleCsvFiles(extra: unknown): {
  id: string;
  filename: string;
  orig_name?: string;
  url: string;
  download_url?: string;
  size: number;
  rows?: number;
  uploaded_at: number;
}[] {
  let obj: Record<string, unknown> | null = null;
  if (typeof extra === 'string') {
    try {
      const parsed = JSON.parse(extra);
      if (parsed && typeof parsed === 'object') obj = parsed as Record<string, unknown>;
    } catch {
      /* ignore */
    }
  } else if (extra && typeof extra === 'object') {
    obj = extra as Record<string, unknown>;
  }
  if (!obj || !Array.isArray(obj.csv_files)) return [];
  return obj.csv_files.filter(
    (f): f is {
      id: string;
      filename: string;
      orig_name?: string;
      url: string;
      download_url?: string;
      size: number;
      rows?: number;
      uploaded_at: number;
    } => Boolean(f && typeof f === 'object' && typeof (f as { id?: unknown }).id === 'string' && typeof (f as { url?: unknown }).url === 'string'),
  );
}

export function fmtBytes(bytes: number | null | undefined): string {
  const n = Number(bytes);
  if (!Number.isFinite(n) || n <= 0) return '0 B';
  if (n < 1024) return `${Math.round(n)} B`;
  if (n < 1024 * 1024) return `${(n / 1024).toFixed(1)} KB`;
  return `${(n / 1024 / 1024).toFixed(2)} MB`;
}

/** 加热调制策略可读文案（compact=true 返回紧凑徽章文案，如 TM·4步） */
export function formatHeaterProfile(profile: string | null | undefined, compact = false): string {
  const p = String(profile || '').trim();
  if (!p || p === 'fixed_300c_100ms') return compact ? '单点' : '单点 300°C';
  if (p === 'tm_4step_200_260_320_380') return compact ? 'TM·4步' : '4步温调 200–380°C';
  if (p === 'tm_6step_180_220_260_300_340_380') return compact ? 'TM·6步' : '6步温调 180–380°C';
  const m = p.match(/^tm_(\d+)step/i);
  if (m) return compact ? `TM·${m[1]}步` : `${m[1]}步温调`;
  return p;
}

export function isTmHeaterProfile(profile: string | null | undefined): boolean {
  return /^tm_/i.test(String(profile || '').trim());
}

/** 提取样本 extra_features_json 中的多步温度调制摘要（tm） */
export function extractTmSummary(extra: unknown): TmSummary | null {
  let obj: Record<string, unknown> | null = null;
  if (typeof extra === 'string') {
    try {
      const parsed = JSON.parse(extra);
      if (parsed && typeof parsed === 'object') obj = parsed as Record<string, unknown>;
    } catch {
      /* ignore */
    }
  } else if (extra && typeof extra === 'object') {
    obj = extra as Record<string, unknown>;
  }
  if (!obj || !obj.tm || typeof obj.tm !== 'object') return null;
  const tm = obj.tm as Partial<TmSummary>;
  if (!Array.isArray(tm.steps) || tm.steps.length < 2) return null;
  return tm as TmSummary;
}
