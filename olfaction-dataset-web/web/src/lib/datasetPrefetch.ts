import { apiGet } from './api';
import type { BatchList, SampleList } from './types';

/**
 * 数据集首屏（默认筛选 + 第一页）的轻量预取缓存。
 *
 * 切换 Tab 时页面组件一挂载就发 /samples 与 /batches 两个请求，等返回期间列表是空的
 * （只剩一个小转圈），体感上就是「点一下、卡一下」。这里在悬停 / 空闲时先把这一屏常用的
 * 数据取回来，进入页面时先用缓存同步渲染，再在后台静默刷新一次（stale-while-revalidate）。
 * 只缓存「无筛选的第 1 页」，带任何筛选条件仍走正常请求，不会串数据。
 */
export type DatasetFirstPage = {
  at: number;
  list: SampleList;
  batches: BatchList['items'];
};

export const FIRST_PAGE_PARAMS = { page: 1, pageSize: 20, sort: 'id_desc' } as const;
const TTL_MS = 30_000;

let cached: DatasetFirstPage | null = null;
let inflight: Promise<DatasetFirstPage | null> | null = null;

/** 缓存还新鲜就返回，过期 / 没有则 null（纯读取，不发请求） */
export function peekDatasetFirstPage(): DatasetFirstPage | null {
  if (!cached) return null;
  if (Date.now() - cached.at > TTL_MS) return null;
  return cached;
}

/** 记住一次默认首屏结果（页面正常加载成功后调用，方便来回切 Tab 时秒开） */
export function rememberDatasetFirstPage(list: SampleList, batches: BatchList['items']) {
  cached = { at: Date.now(), list, batches };
}

/** 预热默认首屏：已有新鲜缓存 / 正在请求则复用，不重复发请求；失败静默，下次进入页面会重试 */
export function prefetchDatasetFirstPage(): Promise<DatasetFirstPage | null> {
  const fresh = peekDatasetFirstPage();
  if (fresh) return Promise.resolve(fresh);
  if (inflight) return inflight;

  const p = Promise.all([
    apiGet<SampleList>('/samples', FIRST_PAGE_PARAMS as unknown as Record<string, string | number>),
    apiGet<BatchList>('/batches'),
  ])
    .then(([list, batchList]) => {
      const next: DatasetFirstPage = { at: Date.now(), list, batches: batchList.items };
      cached = next;
      return next;
    })
    .catch(() => null)
    .finally(() => {
      if (inflight === p) inflight = null;
    });
  inflight = p;
  return p;
}
