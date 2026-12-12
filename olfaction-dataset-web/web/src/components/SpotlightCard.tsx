import { useRef, useState } from 'react';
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
 * Linear / Apple 级流光聚光灯 3D 玻璃卡片：
 * 指针移动时，1px 金属边框与卡片内部同步生成丝滑追随光斑 + 轻微 3D 倾斜。
 */
export function SpotlightCard({
  children,
  className = '',
  innerClassName = '',
  accent = 'emerald',
  maxTilt = 4.5,
}: Props) {
  const ref = useRef<HTMLDivElement | null>(null);
  const [pos, setPos] = useState({ x: 50, y: 50, rx: 0, ry: 0, hover: false });
  const rgb = ACCENT_RGB[accent];

  const onMove = (e: React.PointerEvent<HTMLDivElement>) => {
    const el = ref.current;
    if (!el) return;
    const r = el.getBoundingClientRect();
    const px = ((e.clientX - r.left) / Math.max(1, r.width)) * 100;
    const py = ((e.clientY - r.top) / Math.max(1, r.height)) * 100;
    const ry = (px / 100 - 0.5) * maxTilt * 2;
    const rx = (0.5 - py / 100) * maxTilt * 2;
    setPos({ x: px, y: py, rx, ry, hover: true });
  };

  const onLeave = () => setPos((p) => ({ ...p, rx: 0, ry: 0, hover: false }));

  return (
    <div
      ref={ref}
      onPointerMove={onMove}
      onPointerLeave={onLeave}
      className={`group relative rounded-[24px] p-[1px] transition-transform duration-300 ease-out will-change-transform ${className}`}
      style={{
        perspective: '1100px',
        transform: `perspective(1100px) rotateX(${pos.rx.toFixed(2)}deg) rotateY(${pos.ry.toFixed(2)}deg)`,
        background: pos.hover
          ? `radial-gradient(360px circle at ${pos.x}% ${pos.y}%, rgba(${rgb}, 0.72), rgba(255,255,255,0.12) 48%, rgba(255,255,255,0.04) 100%)`
          : 'linear-gradient(155deg, rgb(var(--c-line) / 0.16), rgb(var(--c-line) / 0.04) 55%, rgb(var(--c-line) / 0.08))',
      }}
    >
      <div
        className={`liquid-glass relative h-full w-full overflow-hidden rounded-[23px] ${innerClassName}`}
      >
        {/* 内部追随光晕 */}
        <div
          aria-hidden
          className="pointer-events-none absolute inset-0 transition-opacity duration-300"
          style={{
            opacity: pos.hover ? 1 : 0,
            background: `radial-gradient(320px circle at ${pos.x}% ${pos.y}%, rgba(${rgb}, 0.18), transparent 68%)`,
          }}
        />
        <div className="relative z-10 h-full">{children}</div>
      </div>
    </div>
  );
}
