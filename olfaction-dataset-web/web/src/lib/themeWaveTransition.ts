import { flushSync } from 'react-dom';

export type ThemeMode = 'dark' | 'light';

type ViewTransitionLike = {
  ready: Promise<void>;
  finished: Promise<void>;
  skipTransition?: () => void;
};

type DocumentWithVT = Document & {
  startViewTransition?: (cb: () => void) => ViewTransitionLike;
};

/** 液态波浪从左到右扫过时长（与 index.css 中 animation-duration 保持一致） */
const WAVE_DURATION_MS = 1450;

let activeCleanup: (() => void) | null = null;
let activeTransition: ViewTransitionLike | null = null;

/**
 * 同步将目标主题写到 <html>，避免在 ViewTransition 截图前出现未同步样式
 */
export function applyThemeToDom(theme: ThemeMode): void {
  const root = document.documentElement;
  root.setAttribute('data-theme', theme);
  root.classList.toggle('dark', theme === 'dark');
  const meta = document.querySelector('meta[name="theme-color"]');
  if (meta) meta.setAttribute('content', theme === 'dark' ? '#090B0E' : '#FAFAFB');
}

/**
 * 不支持 View Transitions API 时的轻量降级：纯 CSS GPU 合成层波浪幕布从左到右扫过
 */
function runFallbackWaveCurtain(nextTheme: ThemeMode, commitState: () => void): void {
  const curtain = document.createElement('div');
  curtain.className = `theme-wave-fallback theme-wave-fallback--${nextTheme}`;
  curtain.setAttribute('aria-hidden', 'true');
  document.body.appendChild(curtain);

  let switched = false;
  let cleaned = false;

  const switchTimer = window.setTimeout(() => {
    if (cleaned || switched) return;
    switched = true;
    applyThemeToDom(nextTheme);
    commitState();
  }, Math.round(WAVE_DURATION_MS * 0.48));

  const cleanup = () => {
    if (cleaned) return;
    cleaned = true;
    window.clearTimeout(switchTimer);
    window.clearTimeout(endTimer);
    if (!switched) {
      switched = true;
      applyThemeToDom(nextTheme);
      commitState();
    }
    curtain.remove();
    if (activeCleanup === cleanup) activeCleanup = null;
  };

  const endTimer = window.setTimeout(cleanup, WAVE_DURATION_MS + 120);
  activeCleanup = cleanup;
}

/**
 * 执行「从左到右液态波浪扫屏」主题过渡：
 *   - 优先使用原生 View Transitions API + 纯 CSS GPU 三层矢量波浪 mask-position 平移
 *   - 零每帧 JS/SVG 重绘、零高斯模糊光栅化、过渡全程 pointer-events: none 不阻塞交互
 *   - 内置绝对超时兜底保护，杜绝任何浏览器或连点场景下的卡死
 */
export function runThemeWaveTransition(nextTheme: ThemeMode, commitState: () => void): void {
  if (activeCleanup) {
    activeCleanup();
    activeCleanup = null;
  }
  if (activeTransition?.skipTransition) {
    try {
      activeTransition.skipTransition();
    } catch {
      /* ignore */
    }
    activeTransition = null;
  }

  const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  if (reducedMotion) {
    applyThemeToDom(nextTheme);
    commitState();
    return;
  }

  const doc = document as DocumentWithVT;

  if (typeof doc.startViewTransition === 'function') {
    const root = document.documentElement;
    root.classList.add('theme-wave-active');
    root.dataset.themeWaveTarget = nextTheme;

    // 当首屏 3D 球体处于视口内时启用实时分层：3D 画布全程 60fps 持续旋转并随波浪连续变色，绝不冻结
    const hero3d = document.querySelector<HTMLElement>('.hero-3d-live');
    const heroFg = document.querySelector<HTMLElement>('.hero-fg-layer');
    let live3d = false;
    if (hero3d && heroFg) {
      const rect3d = hero3d.getBoundingClientRect();
      if (rect3d.bottom > 90 && rect3d.top < window.innerHeight - 60) {
        live3d = true;
        const fgTop = heroFg.getBoundingClientRect().top;
        root.style.setProperty('--wave-hero-top', `${fgTop.toFixed(1)}px`);
        root.classList.add('theme-wave-live-3d');
      }
    }

    let cleaned = false;
    let safetyTimer = 0;
    let transition: ViewTransitionLike | null = null;

    const cleanup = () => {
      if (cleaned) return;
      cleaned = true;
      if (safetyTimer) {
        window.clearTimeout(safetyTimer);
        safetyTimer = 0;
      }
      root.classList.remove('theme-wave-active');
      if (live3d) {
        root.classList.remove('theme-wave-live-3d');
        root.style.removeProperty('--wave-hero-top');
      }
      delete root.dataset.themeWaveTarget;
      if (activeCleanup === cleanup) activeCleanup = null;
      if (activeTransition === transition) activeTransition = null;
    };
    activeCleanup = cleanup;

    try {
      transition = doc.startViewTransition(() => {
        applyThemeToDom(nextTheme);
        flushSync(() => {
          commitState();
        });
      });
      activeTransition = transition;
    } catch {
      cleanup();
      applyThemeToDom(nextTheme);
      commitState();
      return;
    }

    // 绝对超时兜底：确保任何极端环境下过渡层都会被强制清理，绝不卡死页面
    safetyTimer = window.setTimeout(() => {
      try {
        transition?.skipTransition?.();
      } catch {
        /* ignore */
      }
      cleanup();
    }, WAVE_DURATION_MS + 350);

    transition.finished
      .catch(() => {
        /* ignore aborted transition */
      })
      .finally(() => {
        cleanup();
      });
    return;
  }

  runFallbackWaveCurtain(nextTheme, commitState);
}
