import { useEffect, useRef, useState } from "react";
import { IdleTimer, isBusy, onBusyChange } from "../session/idle";

/** 算“操作”的窗口事件（规格 §8.1：鼠标移动、点击、滚轮、键盘）。设备画面自己变化不算。 */
const ACTIVITY = ["mousemove", "mousedown", "wheel", "keydown"] as const;

/**
 * 连着设备时，PicoLink 窗口里 minutes 分钟没有操作就调用 onExpire（只调一次）。
 * 返回最后 30 秒里剩下的秒数（用来在状态行提醒），其他时候是 null。
 */
export function useIdleDisconnect(active: boolean, minutes: number, onExpire: () => void): number | null {
  const [warnLeft, setWarnLeft] = useState<number | null>(null);
  const timer = useRef<IdleTimer | null>(null);
  const expire = useRef(onExpire);
  expire.current = onExpire;

  // 连上时新建计时器，断开时丢掉
  useEffect(() => {
    if (!active) {
      timer.current = null;
      setWarnLeft(null);
      return;
    }
    const t = new IdleTimer(minutes, Date.now());
    t.setBusy(isBusy(), Date.now());
    timer.current = t;

    // 浏览器在页面内容变化、滚动后可能补发坐标不变的 mousemove，这种不算操作
    let lastX = NaN;
    let lastY = NaN;
    const onActivity = (e: Event) => {
      if (e.type === "mousemove") {
        const m = e as MouseEvent;
        if (m.screenX === lastX && m.screenY === lastY) return;
        lastX = m.screenX;
        lastY = m.screenY;
      }
      t.activity(Date.now());
      setWarnLeft((w) => (w == null ? w : null));
    };
    for (const ev of ACTIVITY) window.addEventListener(ev, onActivity, { capture: true, passive: true });
    const unBusy = onBusyChange((b) => t.setBusy(b, Date.now()));

    const tick = window.setInterval(() => {
      const r = t.check(Date.now());
      if (r.kind === "warn") setWarnLeft(Math.ceil(r.leftMs / 1000));
      else setWarnLeft((w) => (w == null ? w : null));
      if (r.kind === "expire") expire.current();
    }, 1000);

    return () => {
      for (const ev of ACTIVITY) window.removeEventListener(ev, onActivity, { capture: true });
      unBusy();
      window.clearInterval(tick);
    };
    // minutes 变化在下面单独处理（不重建计时器）
  }, [active]);

  // 改设置：从现在起重新计时
  useEffect(() => {
    timer.current?.setMinutes(minutes, Date.now());
    setWarnLeft(null);
  }, [minutes]);

  return warnLeft;
}
