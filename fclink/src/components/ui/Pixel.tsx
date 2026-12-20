import { createContext, useCallback, useContext, useEffect, useRef, useState, type ReactNode } from "react";
import { Icon } from "./Icon";

/* ---------------------------------------------------------------- 分格条 */

/** 分格条：value 0..1，按格子跳（向下取整），不连续增长 */
export function SegBar({ value, cells = 10, big = false, label }: { value: number | null; cells?: number; big?: boolean; label?: string }) {
  const on = value == null ? 0 : Math.max(0, Math.min(cells, Math.floor(value * cells + 1e-9)));
  return (
    <div className={`segbar ${big ? "segbar-big" : ""}`} role="progressbar" aria-label={label} aria-valuenow={value == null ? undefined : Math.round(value * 100)}>
      {Array.from({ length: cells }, (_, i) => (
        <i key={i} className={i < on ? "on" : ""} />
      ))}
    </div>
  );
}

/* ---------------------------------------------------------------- 横幅 */

export type BannerKind = "ok" | "warn" | "error" | "info";

export function Banner({ kind, children, onClose }: { kind: BannerKind; children: ReactNode; onClose?: () => void }) {
  const icon = kind === "ok" ? "ok" : kind === "warn" ? "warn" : kind === "error" ? "close" : "log";
  return (
    <div className={`banner banner-${kind}`} role={kind === "error" ? "alert" : "status"}>
      <Icon name={icon} />
      <div className="grow">
        <span>{children}</span>
      </div>
      {onClose && (
        <button className="btn btn-small btn-icon" onClick={onClose} title="关闭">
          <Icon name="close" />
        </button>
      )}
    </div>
  );
}

/* ---------------------------------------------------------------- 反色闪 */

/** trigger 变化时，整个内容区反色约 80 ms（模仿墨水屏全刷）。enabled=false 时不闪。 */
export function InkFlash({ trigger, enabled }: { trigger: string; enabled: boolean }) {
  const [on, setOn] = useState(false);
  const first = useRef(true);
  useEffect(() => {
    if (first.current) {
      first.current = false;
      return;
    }
    if (!enabled || window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;
    setOn(true);
    const t = window.setTimeout(() => setOn(false), 80);
    return () => window.clearTimeout(t);
  }, [trigger, enabled]);
  return on ? <div className="ink-flash" aria-hidden /> : null;
}

/* ---------------------------------------------------------------- 对话框（替代系统的 confirm / alert） */

interface ConfirmOpts {
  title: string;
  text: string;
  ok?: string;
  danger?: boolean;
  /** 框里加一个勾选项（例如卸载时“同时删除数据”）；结果在 confirmCheck 的 checked 里 */
  check?: { label: string; checked?: boolean };
}

interface DialogReq {
  title: string;
  text: string;
  ok: string;
  cancel: string | null;
  danger: boolean;
  check: { label: string; checked: boolean } | null;
  resolve: (v: { ok: boolean; checked: boolean }) => void;
}

const DialogCtx = createContext<{
  confirm: (o: ConfirmOpts) => Promise<boolean>;
  /** 带勾选项的确认框：返回是否确定，以及勾选项的状态 */
  confirmCheck: (o: ConfirmOpts) => Promise<{ ok: boolean; checked: boolean }>;
  alert: (title: string, text: string) => Promise<void>;
  /** 关掉正开着的框（当作“取消”），例如空闲自动断开时 */
  dismiss: () => void;
}>({ confirm: async () => false, confirmCheck: async () => ({ ok: false, checked: false }), alert: async () => {}, dismiss: () => {} });

export function DialogProvider({ children }: { children: ReactNode }) {
  const [req, setReq] = useState<DialogReq | null>(null);
  const [checked, setChecked] = useState(false);

  const confirmCheck = useCallback(
    (o: ConfirmOpts) =>
      new Promise<{ ok: boolean; checked: boolean }>((resolve) => {
        const check = o.check ? { label: o.check.label, checked: !!o.check.checked } : null;
        setChecked(check?.checked ?? false);
        setReq({ title: o.title, text: o.text, ok: o.ok ?? "确定", cancel: "取消", danger: !!o.danger, check, resolve });
      }),
    [],
  );
  const confirm = useCallback((o: ConfirmOpts) => confirmCheck(o).then((r) => r.ok), [confirmCheck]);
  const alert = useCallback(
    (title: string, text: string) =>
      new Promise<void>((resolve) => setReq({ title, text, ok: "知道了", cancel: null, danger: false, check: null, resolve: () => resolve() })),
    [],
  );

  const done = (v: boolean) => {
    req?.resolve({ ok: v, checked: v && checked });
    setReq(null);
  };
  const dismiss = useCallback(() => {
    setReq((r) => {
      r?.resolve({ ok: false, checked: false });
      return null;
    });
  }, []);

  useEffect(() => {
    if (!req) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key === "Escape") done(false);
      // 焦点在勾选框上时，回车是切换勾选，不是确定
      if (e.key === "Enter" && !(e.target as Element | null)?.closest?.(".check")) done(true);
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  });

  return (
    <DialogCtx.Provider value={{ confirm, confirmCheck, alert, dismiss }}>
      {children}
      {req && (
        <div className="modal-back dither-50" onPointerDown={(e) => e.target === e.currentTarget && done(false)}>
          <div className="modal card" role="dialog" aria-modal aria-label={req.title}>
            <div className="card-title">
              <Icon name={req.danger ? "warn" : "log"} />
              <h3 className="grow">{req.title}</h3>
            </div>
            <p className="selectable modal-text">{req.text}</p>
            {req.check && (
              <label className="check">
                <input type="checkbox" checked={checked} onChange={(e) => setChecked(e.target.checked)} />
                <i className="check-box">{checked && <Icon name="ok" />}</i>
                {req.check.label}
              </label>
            )}
            <div className="row row-end">
              {req.cancel && (
                <button className="btn" onClick={() => done(false)} autoFocus>
                  {req.cancel}
                </button>
              )}
              <button className="btn btn-primary" onClick={() => done(true)} autoFocus={!req.cancel}>
                {req.danger && <Icon name="warn" />}
                {req.ok}
              </button>
            </div>
          </div>
        </div>
      )}
    </DialogCtx.Provider>
  );
}

export function useDialog() {
  return useContext(DialogCtx);
}
