/** 数据集平台前端 API 客户端（同源 /olfaction/api，写接口带 X-Dataset-Token） */

export const BASE_PATH = import.meta.env.BASE_URL.replace(/\/$/, ''); // '' | '/olfaction'
export const API_BASE = `${BASE_PATH}/api`;
export const TOKEN_STORAGE_KEY = 'olfaction.dataset.token';

export class ApiError extends Error {
  status: number;
  details?: unknown;

  constructor(status: number, message: string, details?: unknown) {
    super(message);
    this.status = status;
    this.details = details;
    this.name = 'ApiError';
  }
}

export function getToken(): string {
  try {
    return localStorage.getItem(TOKEN_STORAGE_KEY) || '';
  } catch {
    return '';
  }
}

export function setToken(token: string) {
  try {
    if (token) localStorage.setItem(TOKEN_STORAGE_KEY, token);
    else localStorage.removeItem(TOKEN_STORAGE_KEY);
  } catch {
    /* 隐私模式下忽略 */
  }
}

type Query = Record<string, string | number | boolean | null | undefined>;

export function qs(params?: Query): string {
  if (!params) return '';
  const sp = new URLSearchParams();
  for (const [k, v] of Object.entries(params)) {
    if (v === null || v === undefined || v === '') continue;
    sp.set(k, String(v));
  }
  const s = sp.toString();
  return s ? `?${s}` : '';
}

async function parse<T>(res: Response): Promise<T> {
  const text = await res.text();
  let data: unknown = null;
  if (text) {
    try {
      data = JSON.parse(text);
    } catch {
      data = text;
    }
  }
  if (!res.ok) {
    const body = data as { error?: string; details?: unknown } | null;
    throw new ApiError(res.status, body?.error || `请求失败（HTTP ${res.status}）`, body?.details);
  }
  return data as T;
}

/**
 * 在途 GET 去重：同一 URL 的请求还没回来时，再发一次就复用同一个 Promise。
 * 只合并「正在飞」的请求，落地即从表里删除——不会把旧数据当缓存返回。
 * （场景：页面挂载即预取数据集首屏，用户很快点进数据集页时两侧请求合并成一次。）
 */
const inflightGets = new Map<string, Promise<unknown>>();

export async function apiGet<T>(path: string, params?: Query, init?: RequestInit): Promise<T> {
  const t = getToken();
  const url = `${API_BASE}${path}${qs(params)}`;
  const canDedupe = !init?.signal && (!init?.method || init.method.toUpperCase() === 'GET');
  if (canDedupe) {
    const hit = inflightGets.get(url);
    if (hit) return hit as Promise<T>;
  }
  const p = fetch(url, {
    ...init,
    headers: {
      Accept: 'application/json',
      ...(t ? { 'X-Dataset-Token': t } : {}),
      ...(init?.headers || {}),
    },
  }).then((res) => parse<T>(res));
  if (canDedupe) {
    inflightGets.set(url, p);
    const clear = () => {
      if (inflightGets.get(url) === p) inflightGets.delete(url);
    };
    p.then(clear, clear);
  }
  return p;
}

export async function apiSend<T>(
  method: 'POST' | 'PATCH' | 'DELETE',
  path: string,
  body?: unknown,
  token?: string,
): Promise<T> {
  const t = token ?? getToken();
  const res = await fetch(`${API_BASE}${path}`, {
    method,
    headers: {
      'Content-Type': 'application/json',
      Accept: 'application/json',
      ...(t ? { 'X-Dataset-Token': t } : {}),
    },
    body: body === undefined ? undefined : JSON.stringify(body),
  });
  return parse<T>(res);
}

/** 下载类接口：返回可直接给 <a href> 用的同源地址 */
export function downloadUrl(path: string, params?: Query): string {
  return `${API_BASE}${path}${qs(params)}`;
}

/** 携带 X-Dataset-Token 安全下载文件（令牌不进入 URL） */
export async function downloadWithToken(path: string, filename: string, params?: Query) {
  const t = getToken();
  const res = await fetch(`${API_BASE}${path}${qs(params)}`, {
    headers: { ...(t ? { 'X-Dataset-Token': t } : {}) },
  });
  if (!res.ok) {
    let msg = `下载失败（HTTP ${res.status}）`;
    try {
      const data = (await res.json()) as { error?: string };
      if (data?.error) msg = data.error;
    } catch {
      /* ignore */
    }
    throw new ApiError(res.status, msg);
  }
  const blob = await res.blob();
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  URL.revokeObjectURL(url);
}

/** 触发浏览器下载（带 Token 时后端不校验，导出是只读接口） */
export function triggerDownload(path: string, params?: Query) {
  const a = document.createElement('a');
  a.href = downloadUrl(path, params);
  a.rel = 'noopener';
  a.download = '';
  document.body.appendChild(a);
  a.click();
  a.remove();
}

export type PingResult = {
  ok: boolean;
  service: string;
  version: string;
  serverTime: number;
  dbReady: boolean;
  authRequired: boolean;
  authOk: boolean;
  totalBatches: number | null;
  totalSamples: number | null;
};

export async function ping(token?: string): Promise<PingResult> {
  const t = token ?? getToken();
  const res = await fetch(`${API_BASE}/ping`, {
    headers: { Accept: 'application/json', ...(t ? { 'X-Dataset-Token': t } : {}) },
  });
  return parse<PingResult>(res);
}
