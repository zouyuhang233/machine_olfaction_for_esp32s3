import { createContext, useCallback, useContext, useMemo, useState } from 'react';
import type { ReactNode } from 'react';
import { AlertTriangle, CheckCircle2, Info, X } from 'lucide-react';

type ToastKind = 'success' | 'error' | 'info';
type Toast = { id: number; kind: ToastKind; title: string; desc?: string };

type ToastCtx = {
  push: (kind: ToastKind, title: string, desc?: string) => void;
  success: (title: string, desc?: string) => void;
  error: (title: string, desc?: string) => void;
  info: (title: string, desc?: string) => void;
};

const Ctx = createContext<ToastCtx | null>(null);

let seq = 0;

export function ToastProvider({ children }: { children: ReactNode }) {
  const [items, setItems] = useState<Toast[]>([]);

  const remove = useCallback((id: number) => {
    setItems((list) => list.filter((t) => t.id !== id));
  }, []);

  const push = useCallback(
    (kind: ToastKind, title: string, desc?: string) => {
      seq += 1;
      const id = seq;
      setItems((list) => [...list, { id, kind, title, desc }].slice(-4));
      window.setTimeout(() => remove(id), kind === 'error' ? 7000 : 4200);
    },
    [remove],
  );

  const value = useMemo<ToastCtx>(
    () => ({
      push,
      success: (t, d) => push('success', t, d),
      error: (t, d) => push('error', t, d),
      info: (t, d) => push('info', t, d),
    }),
    [push],
  );

  const tone: Record<ToastKind, string> = {
    success: 'text-emerald',
    error: 'text-rose',
    info: 'text-cyan',
  };
  const Icon = { success: CheckCircle2, error: AlertTriangle, info: Info };

  return (
    <Ctx.Provider value={value}>
      {children}
      <div className="pointer-events-none fixed bottom-5 right-5 z-[80] flex w-[min(380px,calc(100vw-40px))] flex-col gap-2">
        {items.map((t) => {
          const I = Icon[t.kind];
          return (
            <div
              key={t.id}
              className="pointer-events-auto card flex items-start gap-2.5 px-3.5 py-3 shadow-lift animate-fade-up"
            >
              <I size={15} className={`${tone[t.kind]} mt-0.5 shrink-0`} />
              <div className="min-w-0 flex-1">
                <div className="text-[13px] font-medium leading-5">{t.title}</div>
                {t.desc ? <div className="mt-0.5 break-words text-[11.5px] leading-4 text-muted">{t.desc}</div> : null}
              </div>
              <button
                type="button"
                onClick={() => remove(t.id)}
                className="text-faint transition hover:text-ink"
                aria-label="关闭提示"
              >
                <X size={13} />
              </button>
            </div>
          );
        })}
      </div>
    </Ctx.Provider>
  );
}

export function useToast(): ToastCtx {
  const v = useContext(Ctx);
  if (!v) throw new Error('useToast 必须在 ToastProvider 内使用');
  return v;
}
