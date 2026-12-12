import { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState } from 'react';
import type { ReactNode } from 'react';
import { KeyRound, Loader2, ShieldCheck, X } from 'lucide-react';
import { ApiError, ping, getToken, setToken as persistToken } from '../lib/api';
import { useToast } from './ToastContext';

type TokenCtx = {
  token: string;
  hasToken: boolean;
  save: (t: string) => Promise<boolean>;
  clear: () => void;
  /** 写操作守卫：无 Token 时弹窗，返回 false 表示用户取消 */
  ensureToken: () => Promise<boolean>;
  openGate: () => void;
};

const Ctx = createContext<TokenCtx | null>(null);

export function TokenProvider({ children }: { children: ReactNode }) {
  const [token, setTokenState] = useState<string>(() => getToken());
  const [gateOpen, setGateOpen] = useState(false);
  const [draft, setDraft] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const resolver = useRef<((v: boolean) => void) | null>(null);
  const toast = useToast();

  const settle = useCallback((value: boolean) => {
    resolver.current?.(value);
    resolver.current = null;
  }, []);

  const openGate = useCallback(() => {
    setDraft('');
    setError(null);
    setGateOpen(true);
  }, []);

  const requestGate = useCallback(() => {
    setDraft('');
    setError(null);
    setGateOpen(true);
  }, []);

  const ensureToken = useCallback(() => {
    if (token) return Promise.resolve(true);
    return new Promise<boolean>((resolve) => {
      resolver.current = resolve;
      requestGate();
    });
  }, [token, requestGate]);

  const save = useCallback(
    async (value: string) => {
      const v = value.trim();
      if (!v) {
        setError('请输入访问令牌');
        return false;
      }
      setBusy(true);
      setError(null);
      try {
        const res = await ping(v);
        if (!res.authRequired) {
          setError('服务端尚未配置 DATASET_TOKEN，写接口当前被禁用');
          return false;
        }
        if (!res.authOk) {
          setError('令牌校验失败，请向管理员确认 DATASET_TOKEN');
          return false;
        }
        persistToken(v);
        setTokenState(v);
        setGateOpen(false);
        settle(true);
        toast.success('令牌已保存', '写操作（审核 / 建批次 / 冻结版本）已解锁');
        return true;
      } catch (err) {
        setError(err instanceof ApiError ? err.message : (err as Error).message);
        return false;
      } finally {
        setBusy(false);
      }
    },
    [settle, toast],
  );

  const clear = useCallback(() => {
    persistToken('');
    setTokenState('');
    toast.info('已清除本地令牌');
  }, [toast]);

  const cancel = useCallback(() => {
    setGateOpen(false);
    settle(false);
  }, [settle]);

  useEffect(() => {
    if (!gateOpen) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') cancel();
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [gateOpen, cancel]);

  const value = useMemo<TokenCtx>(
    () => ({ token, hasToken: Boolean(token), save, clear, ensureToken, openGate }),
    [token, save, clear, ensureToken, openGate],
  );

  return (
    <Ctx.Provider value={value}>
      {children}
      {gateOpen ? (
        <div className="fixed inset-0 z-[90] flex items-center justify-center px-4">
          <div className="absolute inset-0 bg-black/55 backdrop-blur-[3px]" onClick={cancel} />
          <div className="card relative w-full max-w-[430px] animate-fade-up p-6">
            <button
              type="button"
              onClick={cancel}
              className="absolute right-4 top-4 text-faint transition hover:text-ink"
              aria-label="关闭"
            >
              <X size={16} />
            </button>
            <div className="mb-1 flex items-center gap-2">
              <span className="flex h-8 w-8 items-center justify-center rounded-lg border border-emerald/25 bg-emerald/10 text-emerald">
                <KeyRound size={15} />
              </span>
              <div>
                <div className="text-[15px] font-semibold leading-5">写操作需要访问令牌</div>
                <div className="text-[11.5px] leading-4 text-muted">
                  仅供数据采集与管理人员使用，令牌保存在本机 localStorage
                </div>
              </div>
            </div>
            <form
              className="mt-5"
              onSubmit={(e) => {
                e.preventDefault();
                void save(draft);
              }}
            >
              <label className="label-xs mb-1.5 block" htmlFor="dataset-token">
                X-Dataset-Token
              </label>
              <input
                id="dataset-token"
                type="password"
                autoFocus
                value={draft}
                onChange={(e) => setDraft(e.target.value)}
                placeholder="粘贴管理员发放的令牌"
                className="field font-mono"
                autoComplete="off"
              />
              {error ? <div className="mt-2 text-[11.5px] leading-4 text-rose">{error}</div> : null}
              <div className="mt-4 flex items-center justify-between gap-3">
                <div className="flex items-center gap-1.5 text-[10.5px] text-faint">
                  <ShieldCheck size={12} />
                  服务端校验通过后才会保存
                </div>
                <div className="flex gap-2">
                  <button type="button" className="btn btn-ghost" onClick={cancel}>
                    取消
                  </button>
                  <button type="submit" className="btn btn-primary" disabled={busy}>
                    {busy ? <Loader2 size={13} className="animate-spin" /> : null}
                    校验并保存
                  </button>
                </div>
              </div>
            </form>
          </div>
        </div>
      ) : null}
    </Ctx.Provider>
  );
}

export function useToken(): TokenCtx {
  const v = useContext(Ctx);
  if (!v) throw new Error('useToken 必须在 TokenProvider 内使用');
  return v;
}
