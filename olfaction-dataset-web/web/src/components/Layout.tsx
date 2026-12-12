import {
  startTransition,
  useCallback,
  useEffect,
  useLayoutEffect,
  useRef,
  useState,
} from 'react';
import type { ReactNode } from 'react';
import { Link, useLocation, useNavigate } from 'react-router-dom';
import { Database, Github, KeyRound, Moon, Sun } from 'lucide-react';
import { useOverview } from '../app/OverviewContext';
import { useTheme } from '../app/ThemeContext';
import { useToken } from '../app/TokenContext';
import { preloadRoute } from '../app/routes';
import { fmtRel } from '../lib/format';

const NAV = [
  { to: '/', label: '首页' },
  { to: '/dataset', label: '数据集' },
  { to: '/analytics', label: '分析' },
  { to: '/export', label: '导出' },
] as const;

type PillRect = { left: number; width: number; visible: boolean };

export function Layout({ children }: { children: ReactNode }) {
  const { data } = useOverview();
  const { theme, toggle } = useTheme();
  const { hasToken, openGate } = useToken();
  const location = useLocation();
  const navigate = useNavigate();

  const [scrolled, setScrolled] = useState(false);
  // 乐观选中路径：点击 Tab 第 0ms 立即驱动滑块启动，不被页面切换渲染阻塞
  const [optimisticPath, setOptimisticPath] = useState<string | null>(null);
  const [activePill, setActivePill] = useState<PillRect>({ left: 0, width: 0, visible: false });
  const [hoverPill, setHoverPill] = useState<PillRect>({ left: 0, width: 0, visible: false });
  const [pillReady, setPillReady] = useState(false);

  const navRef = useRef<HTMLElement | null>(null);
  const itemRefs = useRef<Record<string, HTMLAnchorElement | null>>({});

  const online = Boolean(data?.device?.online);
  const currentPath = (optimisticPath ?? location.pathname).replace(/\/+$/, '') || '/';
  const isHome = currentPath === '/';

  // 路由真正落地后清空乐观态
  useEffect(() => {
    setOptimisticPath(null);
  }, [location.pathname]);

  useEffect(() => {
    const onScroll = () => {
      const next = window.scrollY > 20;
      setScrolled((prev) => (prev === next ? prev : next));
    };
    onScroll();
    window.addEventListener('scroll', onScroll, { passive: true });
    return () => window.removeEventListener('scroll', onScroll);
  }, []);

  useEffect(() => {
    window.scrollTo({ top: 0, behavior: 'auto' });
  }, [location.pathname]);

  // 精确测量当前激活 Tab 的位置，用纯 GPU transform 滑动胶囊底托
  const measureActivePill = useCallback(() => {
    const el = itemRefs.current[currentPath];
    if (!el) {
      setActivePill((p) => (p.visible ? { ...p, visible: false } : p));
      return;
    }
    const left = el.offsetLeft;
    const width = el.offsetWidth;
    setActivePill({ left, width, visible: true });
  }, [currentPath]);

  useLayoutEffect(() => {
    measureActivePill();
    // 首帧就位后再开启弹簧过渡，避免首次刷新出现滑块从 0 飞入的闪烁
    if (!pillReady) {
      const id = requestAnimationFrame(() => setPillReady(true));
      return () => cancelAnimationFrame(id);
    }
    return undefined;
  }, [measureActivePill, pillReady]);

  useEffect(() => {
    const navEl = navRef.current;
    if (!navEl) return undefined;
    const ro = new ResizeObserver(measureActivePill);
    ro.observe(navEl);
    return () => ro.disconnect();
  }, [measureActivePill]);

  // 空闲时后台静默预热其他核心 Tab 分包，后续切换全程 0 网络等待
  useEffect(() => {
    const timer = window.setTimeout(() => {
      preloadRoute('/dataset');
      preloadRoute('/analytics');
      preloadRoute('/export');
      preloadRoute('/database');
    }, 1200);
    return () => window.clearTimeout(timer);
  }, []);

  const handleNavClick = (to: string) => (e: React.MouseEvent<HTMLAnchorElement>) => {
    if (e.metaKey || e.ctrlKey || e.shiftKey || e.altKey || e.button !== 0) return;
    e.preventDefault();
    if (to === location.pathname) {
      window.scrollTo({ top: 0, behavior: 'smooth' });
      return;
    }
    // 1. 先立即驱动滑块滑过去（同步高优先级）
    setOptimisticPath(to);
    // 2. 用并发低优先级过渡切路由，避免掉帧
    startTransition(() => {
      navigate(to);
    });
  };

  const handleTabHover = (to: string) => {
    preloadRoute(to);
    const el = itemRefs.current[to];
    if (!el || to === currentPath) {
      setHoverPill((p) => (p.visible ? { ...p, visible: false } : p));
      return;
    }
    setHoverPill({ left: el.offsetLeft, width: el.offsetWidth, visible: true });
  };

  const clearTabHover = () => {
    setHoverPill((p) => (p.visible ? { ...p, visible: false } : p));
  };

  const isDatabase = currentPath === '/database';

  return (
    <div className="flex min-h-screen flex-col">
      {/* 悬浮式 Liquid Glass 导航岛（固定宽度避免 max-width 重排，GPU 独立合成层） */}
      <header className="sticky top-0 z-50 px-4 pt-3.5 sm:px-6">
        <div
          className={`glass-nav mx-auto flex h-[54px] max-w-[1160px] items-center justify-between rounded-full px-3.5 sm:px-4 ${
            scrolled ? 'glass-nav--scrolled' : ''
          }`}
        >
          {/* 左：大葱吉祥物 Logo + Olfaction */}
          <Link
            to="/"
            onClick={handleNavClick('/')}
            onMouseEnter={() => preloadRoute('/')}
            className="group flex items-center gap-2.5 pl-1 text-[14.5px] font-semibold tracking-[-0.02em] text-ink"
            title={
              online
                ? `${data?.device?.id ?? 'Olfaction-ESP32'} 在线`
                : `终端离线${data?.device?.lastSeen ? ` · ${fmtRel(data.device.lastSeen)}` : ''}`
            }
          >
            <span className="relative flex h-8 w-8 items-center justify-center rounded-full border border-line/12 bg-white/95 p-0.5 shadow-sm transition-transform duration-200 group-hover:scale-105">
              <img
                src={`${import.meta.env.BASE_URL}logo.png`}
                alt="Olfaction"
                className="h-full w-full rounded-full object-contain"
              />
              {online ? (
                <span className="absolute -right-0.5 -top-0.5 h-2.5 w-2.5 rounded-full border-2 border-canvas bg-emerald" />
              ) : null}
            </span>
            <span>Olfaction</span>
          </Link>

          {/* 中：带 GPU 液态玻璃弹簧滑块的居中 Tab 胶囊 */}
          <nav
            ref={navRef}
            onMouseLeave={clearTabHover}
            className="relative flex items-center gap-1 rounded-full bg-line/[0.045] p-1"
            aria-label="主导航"
          >
            {/* 悬停预览微光底托 */}
            <span
              aria-hidden
              className="nav-hover-indicator pointer-events-none absolute inset-y-1 left-0 rounded-full"
              style={{
                width: `${hoverPill.width}px`,
                transform: `translate3d(${hoverPill.left}px, 0, 0)`,
                opacity: hoverPill.visible ? 1 : 0,
              }}
            />

            {/* 激活态液态玻璃弹簧滑块 */}
            <span
              aria-hidden
              className={`nav-pill-indicator pointer-events-none absolute inset-y-1 left-0 rounded-full ${
                pillReady ? 'nav-pill-indicator--animated' : ''
              }`}
              style={{
                width: `${activePill.width}px`,
                transform: `translate3d(${activePill.left}px, 0, 0)`,
                opacity: activePill.visible ? 1 : 0,
              }}
            />

            {NAV.map((item) => {
              const active = currentPath === item.to;
              return (
                <Link
                  key={item.to}
                  to={item.to}
                  ref={(node) => {
                    itemRefs.current[item.to] = node;
                  }}
                  onClick={handleNavClick(item.to)}
                  onMouseEnter={() => handleTabHover(item.to)}
                  onFocus={() => handleTabHover(item.to)}
                  aria-current={active ? 'page' : undefined}
                  className={`relative z-10 select-none rounded-full px-3.5 py-1.5 text-[13px] transition-colors duration-200 sm:px-4 ${
                    active ? 'font-medium text-ink' : 'text-muted hover:text-ink'
                  }`}
                >
                  {item.label}
                </Link>
              );
            })}
          </nav>

          {/* 右：数据库管理入口 + 令牌 / 外观按钮 */}
          <div className="flex items-center gap-1.5">
            <Link
              to="/database"
              onClick={handleNavClick('/database')}
              onMouseEnter={() => preloadRoute('/database')}
              onFocus={() => preloadRoute('/database')}
              aria-current={isDatabase ? 'page' : undefined}
              className={`btn-sheen inline-flex h-8 items-center gap-1.5 rounded-full border px-3.5 text-[12.5px] font-medium transition-colors duration-200 ${
                isDatabase
                  ? 'border-emerald/55 bg-emerald/[0.18] text-emerald shadow-[0_0_20px_-6px_rgba(16,185,129,0.75)]'
                  : 'border-emerald/30 bg-emerald/[0.1] text-emerald hover:border-emerald/55 hover:bg-emerald/[0.18]'
              }`}
            >
              <Database size={13} />
              <span>数据库</span>
            </Link>

            {!isHome ? (
              <button
                type="button"
                onClick={openGate}
                className="flex h-8 w-8 items-center justify-center rounded-full border border-line/10 bg-line/[0.04] text-muted transition-colors duration-200 hover:border-line/20 hover:text-ink"
                title={hasToken ? '已授权访问令牌' : '配置写操作访问令牌'}
                aria-label="访问令牌"
              >
                <KeyRound size={13} className={hasToken ? 'text-emerald' : ''} />
              </button>
            ) : null}

            <button
              type="button"
              onClick={toggle}
              className="flex h-8 w-8 items-center justify-center rounded-full border border-line/10 bg-line/[0.04] text-muted transition-colors duration-200 hover:border-line/20 hover:text-ink"
              title={theme === 'dark' ? '切换浅色外观' : '切换深色外观'}
              aria-label="切换主题"
            >
              {theme === 'dark' ? <Sun size={14} /> : <Moon size={14} />}
            </button>
          </div>
        </div>
      </header>

      <main className="flex-1">{children}</main>

      {/* 极简规范备案页脚 */}
      <footer className="mt-24 border-t border-line/[0.07]">
        <div className="mx-auto flex max-w-[1160px] flex-col items-center justify-between gap-4 px-5 py-7 text-[12.5px] text-faint sm:flex-row sm:px-6">
          <div className="flex flex-wrap items-center justify-center gap-x-2.5 gap-y-1.5 sm:justify-start">
            <span className="h-1.5 w-1.5 rounded-full bg-emerald" />
            <span>© 2026 邹宇航 · ECUT ·</span>
            <a
              className="transition hover:text-ink"
              href="https://beian.miit.gov.cn/"
              target="_blank"
              rel="noopener noreferrer"
            >
              赣ICP备2026009740号
            </a>
            <a
              className="ml-1 inline-flex items-center gap-1.5 transition hover:text-ink"
              href="https://beian.mps.gov.cn/#/query/webSearch?code=36032302000096"
              target="_blank"
              rel="noopener noreferrer"
            >
              <img
                src={`${import.meta.env.BASE_URL}ghs.png`}
                alt="公安备案徽标"
                className="h-4 w-4 shrink-0 object-contain"
              />
              <span>赣公网安备36032302000096号</span>
            </a>
          </div>

          <div className="flex items-center gap-6">
            <a className="transition hover:text-ink" href="/host-h5/" target="_blank" rel="noopener noreferrer">
              H5 移动端
            </a>
            <Link
              className="transition hover:text-ink"
              to="/dataset"
              onClick={handleNavClick('/dataset')}
              onMouseEnter={() => preloadRoute('/dataset')}
            >
              科研数据集
            </Link>
            <a
              className="inline-flex items-center gap-1.5 transition hover:text-ink"
              href="https://github.com/zouyuhang233/machine_olfaction_for_esp32s3"
              target="_blank"
              rel="noopener noreferrer"
            >
              <Github size={14} />
              <span>GitHub</span>
            </a>
          </div>
        </div>
      </footer>
    </div>
  );
}
