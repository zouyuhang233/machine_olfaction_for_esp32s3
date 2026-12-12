import { useEffect, useState } from 'react';
import type { ReactNode } from 'react';
import { Link, NavLink, useLocation } from 'react-router-dom';
import { Database, Github, KeyRound, Moon, Sun } from 'lucide-react';
import { useOverview } from '../app/OverviewContext';
import { useTheme } from '../app/ThemeContext';
import { useToken } from '../app/TokenContext';
import { fmtRel } from '../lib/format';

const NAV = [
  { to: '/', label: '首页' },
  { to: '/dataset', label: '数据集' },
  { to: '/analytics', label: '分析' },
  { to: '/export', label: '导出' },
];

export function Layout({ children }: { children: ReactNode }) {
  const { data } = useOverview();
  const { theme, toggle } = useTheme();
  const { hasToken, openGate } = useToken();
  const location = useLocation();
  const [scrolled, setScrolled] = useState(false);

  const online = Boolean(data?.device?.online);
  const isHome = location.pathname === '/';

  useEffect(() => {
    const onScroll = () => setScrolled(window.scrollY > 18);
    onScroll();
    window.addEventListener('scroll', onScroll, { passive: true });
    return () => window.removeEventListener('scroll', onScroll);
  }, []);

  useEffect(() => {
    window.scrollTo({ top: 0, behavior: 'auto' });
  }, [location.pathname]);

  return (
    <div className="flex min-h-screen flex-col">
      {/* 悬浮式 Liquid Glass 导航岛（字少、高质感镜面玻璃、丝滑聚光） */}
      <header className="sticky top-0 z-50 px-4 pt-3.5 sm:px-6">
        <div
          className={`mx-auto flex h-[54px] items-center justify-between rounded-full px-3.5 transition-all duration-500 ease-out sm:px-4 ${
            scrolled ? 'glass-nav max-w-[960px]' : 'glass-nav max-w-[1160px]'
          }`}
        >
          {/* 左：精致环形微光标志 + 极简单词 */}
          <Link
            to="/"
            className="group flex items-center gap-2.5 pl-1 text-[14.5px] font-semibold tracking-[-0.02em] text-ink"
            title={
              online
                ? `${data?.device?.id ?? 'Olfaction-ESP32'} 在线`
                : `终端离线${data?.device?.lastSeen ? ` · ${fmtRel(data.device.lastSeen)}` : ''}`
            }
          >
            <span className="relative flex h-8 w-8 items-center justify-center rounded-full border border-line/12 bg-white/95 p-0.5 shadow-sm transition group-hover:scale-105">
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

          {/* 中：居中高光悬浮胶囊切换（纯文字、丝滑选中底托） */}
          <nav
            className="flex items-center gap-1 rounded-full bg-line/[0.04] p-1"
            aria-label="主导航"
          >
            {NAV.map((item) => (
              <NavLink
                key={item.to}
                to={item.to}
                end={item.to === '/'}
                className={({ isActive }) =>
                  `rounded-full px-3.5 py-1.5 text-[13px] transition-all duration-200 sm:px-4 ${
                    isActive
                      ? 'bg-line/[0.12] font-medium text-ink shadow-[inset_0_1px_0_rgba(255,255,255,0.18)]'
                      : 'text-muted hover:text-ink'
                  }`
                }
              >
                {item.label}
              </NavLink>
            ))}
          </nav>

          {/* 右：数据库管理入口 + 精致圆钮 */}
          <div className="flex items-center gap-1.5">
            <NavLink
              to="/database"
              className={({ isActive }) =>
                `btn-sheen inline-flex h-8 items-center gap-1.5 rounded-full border px-3.5 text-[12.5px] font-medium transition ${
                  isActive
                    ? 'border-emerald/55 bg-emerald/[0.18] text-emerald shadow-[0_0_20px_-6px_rgba(16,185,129,0.75)]'
                    : 'border-emerald/30 bg-emerald/[0.1] text-emerald hover:border-emerald/55 hover:bg-emerald/[0.18]'
                }`
              }
            >
              <Database size={13} />
              <span>数据库</span>
            </NavLink>

            {!isHome ? (
              <button
                type="button"
                onClick={openGate}
                className="flex h-8 w-8 items-center justify-center rounded-full border border-line/10 bg-line/[0.04] text-muted transition hover:border-line/20 hover:text-ink"
                title={hasToken ? '已授权访问令牌' : '配置写操作访问令牌'}
                aria-label="访问令牌"
              >
                <KeyRound size={13} className={hasToken ? 'text-emerald' : ''} />
              </button>
            ) : null}

            <button
              type="button"
              onClick={toggle}
              className="flex h-8 w-8 items-center justify-center rounded-full border border-line/10 bg-line/[0.04] text-muted transition hover:border-line/20 hover:text-ink"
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
            <Link className="transition hover:text-ink" to="/dataset">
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
