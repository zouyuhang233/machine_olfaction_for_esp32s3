import { useEffect, useRef } from 'react';
import type { ReactNode } from 'react';

type Props = {
  children: ReactNode;
  className?: string;
  innerClassName?: string;
  accent?: 'emerald' | 'cyan' | 'violet' | 'amber';
  maxTilt?: number;
};

const ACCENT_RGB: Record<NonNullable<Props['accent']>, string> = {
  emerald: '16, 185, 129',
  cyan: '6, 182, 212',
  violet: '139, 124, 246',
  amber: '245, 176, 65',
};

/**
 * Linear / Apple 级流光聚光灯 3D 玻璃卡片（零 React 重渲染版）：
 * 通过 requestAnimationFrame 直接写入 DOM transform 与聚光灯背景，120fps 顺滑不触发子树重绘。
 */
export function SpotlightCard({
  children,
  className = '',
  innerClassName = '',
  accent = 'emerald',
  maxTilt = 4.5,
}: Props) {
  const outerRef = useRef<HTMLDivElement | null>(null);
  const glowRef = useRef<HTMLDivElement | null>(null);
  const rafRef = useRef(0);
  const rgb = ACCENT_RGB[accent];

  useEffect(() => () => cancelAnimationFrame(rafRef.current), []);

  const onMove = (e: React.PointerEvent<HTMLDivElement>) => {
    const outer = outerRef.current;
    const glow = glowRef.current;
    if (!outer || !glow) return;
    const clientX = e.clientX;
    const clientY = e.clientY;
    cancelAnimationFrame(rafRef.current);
    rafRef.current = requestAnimationFrame(() => {
      const r = outer.getBoundingClientRect();
      const px = ((clientX - r.left) / Math.max(1, r.width)) * 100;
      const py = ((clientY - r.top) / Math.max(1, r.height)) * 100;
      const ry = (px / 100 - 0.5) * maxTilt * 2;
      const rx = (0.5 - py / 100) * maxTilt * 2;
      outer.style.transform = `perspective(1100px) rotateX(${rx.toFixed(2)}deg) rotateY(${ry.toFixed(2)}deg)`;
      outer.style.background = `radial-gradient(360px circle at ${px.toFixed(1)}% ${py.toFixed(1)}%, rgba(${rgb}, 0.72), rgba(255,255,255,0.12) 48%, rgba(255,255,255,0.04) 100%)`;
      glow.style.opacity = '1';
      glow.style.background = `radial-gradient(320px circle at ${px.toFixed(1)}% ${py.toFixed(1)}%, rgba(${rgb}, 0.18), transparent 68%)`;
    });
  };

  const onLeave = () => {
    cancelAnimationFrame(rafRef.current);
    const outer = outerRef.current;
    const glow = glowRef.current;
    if (outer) {
      outer.style.transform = 'perspective(1100px) rotateX(0deg) rotateY(0deg)';
      outer.style.background =
        'linear-gradient(155deg, rgb(var(--c-line) / 0.16), rgb(var(--c-line) / 0.04) 55%, rgb(var(--c-line) / 0.08))';
    }
    if (glow) {
      glow.style.opacity = '0';
    }
  };

  return (
    <div
      ref={outerRef}
      onPointerMove={onMove}
      onPointerLeave={onLeave}
      className={`group relative rounded-[24px] p-[1px] transition-transform duration-300 ease-out will-change-transform ${className}`}
      style={{
        transform: 'perspective(1100px) rotateX(0deg) rotateY(0deg)',
        background:
          'linear-gradient(155deg, rgb(var(--c-line) / 0.16), rgb(var(--c-line) / 0.04) 55%, rgb(var(--c-line) / 0.08))',
      }}
    >
      <div
        className={`liquid-glass relative h-full w-full overflow-hidden rounded-[23px] ${innerClassName}`}
      >
        <div
          ref={glowRef}
          aria-hidden
          className="pointer-events-none absolute inset-0 opacity-0 transition-opacity duration-300"
        />
        <div className="relative z-10 h-full">{children}</div>
      </div>
    </div>
  );
}
