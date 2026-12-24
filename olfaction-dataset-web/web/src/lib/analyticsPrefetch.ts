import { apiGet } from './api';
import type { Analytics as AnalyticsData } from './types';

/**
 * 分析页（/analytics?scatterLimit=800）的预取与 stale-while-revalidate 缓存。
 *
 * 切到「分析」Tab 时如果缓存已命中，首帧即可直接渲染完整图表与 KPI，
 * 不展示空卡片或转圈加载过程；后台静默刷新一次保持数据新鲜。
 */
const TTL_MS = 60_000;

let cached: { at: number; data: AnalyticsData } | null = null;
let inflight: Promise<AnalyticsData | null> | null = null;

/** 读取缓存（不发请求）。allowStale=true 时即使超过 TTL 也返回旧数据供瞬时首帧展示 */
export function peekAnalytics(allowStale = false): AnalyticsData | null {
  if (!cached) return null;
  if (!allowStale && Date.now() - cached.at > TTL_MS) return null;
  return cached.data;
}

/** 记录最新分析结果 */
export function rememberAnalytics(data: AnalyticsData) {
  cached = { at: Date.now(), data };
}

/** 样本或批次发生写入/删除后清空分析缓存，确保切到分析页立刻刷新 */
export function clearAnalyticsCache() {
  cached = null;
}

/** 预取或复用进行中的 /analytics 请求 */
export function prefetchAnalytics(force = false): Promise<AnalyticsData | null> {
  if (!force) {
    const fresh = peekAnalytics(false);
    if (fresh) return Promise.resolve(fresh);
  }
  if (inflight) return inflight;

  const p = apiGet<AnalyticsData>('/analytics', { scatterLimit: 800 })
    .then((data) => {
      cached = { at: Date.now(), data };
      return data;
    })
    .catch(() => null)
    .finally(() => {
      if (inflight === p) inflight = null;
    });

  inflight = p;
  return p;
}
