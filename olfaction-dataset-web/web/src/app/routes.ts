import { lazy } from 'react';

const loaders = {
  '/': () => import('../pages/Home').then((m) => ({ default: m.Home })),
  '/dataset': () => import('../pages/Dataset').then((m) => ({ default: m.Dataset })),
  '/analytics': () => import('../pages/Analytics').then((m) => ({ default: m.Analytics })),
  '/export': () => import('../pages/Export').then((m) => ({ default: m.ExportPage })),
  '/database': () => import('../pages/Database').then((m) => ({ default: m.DatabasePage })),
} as const;

export type RoutePath = keyof typeof loaders;

export const HomeLazy = lazy(loaders['/']);
export const DatasetLazy = lazy(loaders['/dataset']);
export const AnalyticsLazy = lazy(loaders['/analytics']);
export const ExportLazy = lazy(loaders['/export']);
export const DatabaseLazy = lazy(loaders['/database']);

const ROUTE_ORDER: Record<RoutePath, number> = {
  '/': 0,
  '/dataset': 1,
  '/analytics': 2,
  '/export': 3,
  '/database': 4,
};

const preloaded = new Set<string>();

/** 鼠标悬停 Tab 时提前加载路由分包，点击瞬间零等待 */
export function preloadRoute(path: string) {
  const key = path as RoutePath;
  if (preloaded.has(key) || !(key in loaders)) return;
  preloaded.add(key);
  void loaders[key]().catch(() => {
    preloaded.delete(key);
  });
}

export function getRouteOrder(pathname: string): number {
  const clean = pathname.replace(/\/+$/, '') || '/';
  return (ROUTE_ORDER as Record<string, number>)[clean] ?? 0;
}
