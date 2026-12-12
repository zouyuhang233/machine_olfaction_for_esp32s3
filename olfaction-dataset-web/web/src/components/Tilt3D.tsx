import { useRef, useState } from 'react';
import type { ReactNode } from 'react';

type Props = {
  children: ReactNode;
  className?: string;
  maxTilt?: number;
  glare?: boolean;
};

/**
 * 3D 透视倾斜 + 镜面高光追踪容器
 * 用于上位机显示器舞台、iPhone 3D 展示机身、Bento 技术卡片
 */
export function Tilt3D({ children, className = '', maxTilt = 9, glare = true }: Props) {
  const ref = useRef<HTMLDivElement | null>(null);
  const [style, setStyle] = useState({
    rx: 0,
    ry: 0,
    gx: 50,
    gy: 50,
    active: false,
  });

  const onMove = (e: React.PointerEvent<HTMLDivElement>) => {
    const el = ref.current;
    if (!el) return;
    const r = el.getBoundingClientRect();
    const px = (e.clientX - r.left) / Math.max(1, r.width);
    const py = (e.clientY - r.top) / Math.max(1, r.height);
    const ry = (px - 0.5) * maxTilt * 2;
    const rx = (0.5 - py) * maxTilt * 2;
    setStyle({ rx, ry, gx: px * 100, gy: py * 100, active: true });
  };

  const onLeave = () => {
    setStyle((prev) => ({ ...prev, rx: 0, ry: 0, active: false }));
  };

  return (
    <div
      ref={ref}
      onPointerMove={onMove}
      onPointerLeave={onLeave}
      className={`tilt-3d-wrap ${className}`}
      style={{
        perspective: '1300px',
      }}
    >
      <div
        className="relative h-full w-full transition-transform duration-300 ease-out will-change-transform"
        style={{
          transformStyle: 'preserve-3d',
          transform: `rotateX(${style.rx.toFixed(2)}deg) rotateY(${style.ry.toFixed(2)}deg) scale3d(${
            style.active ? '1.012, 1.012, 1.012' : '1, 1, 1'
          })`,
        }}
      >
        {children}
        {glare ? (
          <div
            aria-hidden
            className="pointer-events-none absolute inset-0 rounded-[inherit] transition-opacity duration-300"
            style={{
              opacity: style.active ? 1 : 0,
              background: `radial-gradient(circle at ${style.gx}% ${style.gy}%, rgba(255,255,255,0.16) 0%, rgba(16,185,129,0.06) 28%, transparent 62%)`,
            }}
          />
        ) : null}
      </div>
    </div>
  );
}
