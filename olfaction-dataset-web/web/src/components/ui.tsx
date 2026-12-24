import type { ReactNode } from 'react';
import { Loader2 } from 'lucide-react';

export function Panel({
  children, className = '', padded = true, flush = false,
}: {
  children: ReactNode;
  className?: string;
  padded?: boolean;
  flush?: boolean;
}) {
  return (
    <section className={`card ${flush ? '' : padded ? 'p-5' : ''} ${className}`}>{children}</section>
  );
}

export function Badge({
  children, tone = '', dot = false, dotClass = 'bg-current', className = '',
}: {
  children: ReactNode;
  tone?: string;
  dot?: boolean;
  dotClass?: string;
  className?: string;
}) {
  return (
    <span className={`chip ${tone} ${className}`}>
      {dot ? <span className={`h-1.5 w-1.5 shrink-0 rounded-full ${dotClass}`} /> : null}
      {children}
    </span>
  );
}

export function Metric({
  label, value, unit, hint, tone = 'text-ink', mono = true,
}: {
  label: string;
  value: string;
  unit?: string;
  hint?: string;
  tone?: string;
  mono?: boolean;
}) {
  return (
    <div>
      <div className="label-xs">{label}</div>
      <div className={`mt-1 flex items-baseline gap-1 ${mono ? 'tnum' : ''}`}>
        <span className={`text-[26px] font-medium leading-8 ${tone}`}>{value}</span>
        {unit ? <span className="text-[11.5px] text-faint">{unit}</span> : null}
      </div>
      {hint ? <div className="mt-0.5 text-[10.5px] leading-4 text-faint">{hint}</div> : null}
    </div>
  );
}

export function Progress({ value, max, tone = 'bg-emerald' }: { value: number; max: number; tone?: string }) {
  const pct = max > 0 ? Math.min(100, Math.round((value / max) * 100)) : 0;
  return (
    <div className="h-1.5 w-full overflow-hidden rounded-full bg-line/[0.07]">
      <div
        className={`h-full rounded-full ${tone} transition-[width] duration-700 ease-out`}
        style={{ width: `${pct}%` }}
      />
    </div>
  );
}

export function SectionHead({
  eyebrow, title, desc, right, className = '',
}: {
  eyebrow?: string;
  title: string;
  desc?: string;
  right?: ReactNode;
  className?: string;
}) {
  void eyebrow;
  return (
    <div className={`flex flex-wrap items-end justify-between gap-4 ${className}`}>
      <div className="min-w-0">
        <h2 className="text-[24px] font-semibold leading-8 tracking-[-0.02em] text-ink">{title}</h2>
        {desc ? <p className="mt-1.5 max-w-[60ch] text-[14px] leading-6 text-muted">{desc}</p> : null}
      </div>
      {right ? <div className="flex shrink-0 items-center gap-2">{right}</div> : null}
    </div>
  );
}

export function Loading({ label = '加载中', height = 160 }: { label?: string; height?: number }) {
  return (
    <div className="flex flex-col items-center justify-center gap-2 text-faint" style={{ height }}>
      <Loader2 size={16} className="animate-spin" />
      <span className="text-[11.5px]">{label}</span>
    </div>
  );
}

export function Empty({ title, desc, action }: { title: string; desc?: string; action?: ReactNode }) {
  return (
    <div className="flex flex-col items-center justify-center gap-2 px-6 py-14 text-center">
      <div className="text-[13px] font-medium text-muted">{title}</div>
      {desc ? <div className="max-w-[46ch] text-[11.5px] leading-5 text-faint">{desc}</div> : null}
      {action ? <div className="mt-2">{action}</div> : null}
    </div>
  );
}

export function ErrorNote({ message, onRetry }: { message: string; onRetry?: () => void }) {
  return (
    <div className="flex flex-wrap items-center justify-between gap-3 rounded-[10px] border border-rose/25 bg-rose/[0.07] px-3.5 py-2.5">
      <div className="text-[12px] leading-4 text-rose">{message}</div>
      {onRetry ? (
        <button type="button" className="btn h-7 px-2.5 text-[11.5px]" onClick={onRetry}>
          重试
        </button>
      ) : null}
    </div>
  );
}

export function KeyValue({ items, columns = 2 }: { items: { k: string; v: ReactNode }[]; columns?: 1 | 2 | 3 }) {
  const grid = columns === 1 ? 'grid-cols-1' : columns === 3 ? 'sm:grid-cols-3' : 'sm:grid-cols-2';
  return (
    <dl className={`grid grid-cols-1 gap-x-6 gap-y-2.5 ${grid}`}>
      {items.map((it) => (
        <div key={it.k} className="flex items-baseline justify-between gap-3 border-b border-line/[0.06] pb-1.5">
          <dt className="shrink-0 text-[11.5px] text-muted">{it.k}</dt>
          <dd className="tnum min-w-0 truncate text-right text-[12px] text-ink">{it.v}</dd>
        </div>
      ))}
    </dl>
  );
}
