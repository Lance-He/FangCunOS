/**
 * 空闲自动断开的计时逻辑（M5 规格 §8.1）。只有纯逻辑，不碰 DOM 和 React，
 * 所以能直接用 node 测试（tests/idle.test.ts）。界面部分在 hooks/useIdleDisconnect.ts。
 *
 * - 操作（PicoLink 窗口里的鼠标、滚轮、键盘）让计时从头开始；
 * - 忙（固件升级、APP 安装或卸载）时不计时，忙完从头开始；
 * - 断开前 IDLE_WARN_MS 提醒；到时间只报一次 expire。
 */

/** 设置里的选项（分钟），0 = 关闭 */
export const IDLE_CHOICES = [0, 5, 10, 30, 60] as const;
export type IdleMinutes = (typeof IDLE_CHOICES)[number];
export const IDLE_DEFAULT: IdleMinutes = 10;
/** 断开前多久在状态行提醒 */
export const IDLE_WARN_MS = 30_000;

export function isIdleMinutes(v: unknown): v is IdleMinutes {
  return (IDLE_CHOICES as readonly unknown[]).includes(v);
}

export type IdleCheck =
  | { kind: "off" } // 设置为关闭
  | { kind: "busy" } // 忙，暂停计时
  | { kind: "counting"; leftMs: number }
  | { kind: "warn"; leftMs: number } // 最后 30 秒
  | { kind: "expire" } // 到时间（只报一次）
  | { kind: "done" }; // 已经报过 expire

export class IdleTimer {
  private limitMs: number;
  private last: number;
  private busy = false;
  private fired = false;

  constructor(minutes: number, now: number) {
    this.limitMs = Math.max(0, minutes) * 60_000;
    this.last = now;
  }

  /** 改设置：从现在起重新计时 */
  setMinutes(minutes: number, now: number): void {
    this.limitMs = Math.max(0, minutes) * 60_000;
    this.last = now;
  }

  /** 一次操作：从现在起重新计时 */
  activity(now: number): void {
    if (!this.fired) this.last = now;
  }

  /** 忙状态变化；忙完时从现在起重新计时 */
  setBusy(busy: boolean, now: number): void {
    if (this.busy && !busy) this.last = now;
    this.busy = busy;
  }

  check(now: number): IdleCheck {
    if (this.fired) return { kind: "done" };
    if (this.limitMs <= 0) return { kind: "off" };
    if (this.busy) return { kind: "busy" };
    const leftMs = this.limitMs - (now - this.last);
    if (leftMs <= 0) {
      this.fired = true;
      return { kind: "expire" };
    }
    return leftMs <= IDLE_WARN_MS ? { kind: "warn", leftMs } : { kind: "counting", leftMs };
  }
}

/**
 * 全局的“忙”计数。安装、卸载、升级开始时 beginBusy()，结束时调用它返回的函数
 * （放在 finally 里；切到别的页、组件卸掉后操作还在跑，也能正确结束）。
 */
let busyCount = 0;
const busyListeners = new Set<(busy: boolean) => void>();

export function beginBusy(): () => void {
  let ended = false;
  busyCount++;
  if (busyCount === 1) busyListeners.forEach((l) => l(true));
  return () => {
    if (ended) return;
    ended = true;
    busyCount--;
    if (busyCount === 0) busyListeners.forEach((l) => l(false));
  };
}

export function isBusy(): boolean {
  return busyCount > 0;
}

/** 订阅忙状态变化，返回取消订阅的函数 */
export function onBusyChange(l: (busy: boolean) => void): () => void {
  busyListeners.add(l);
  return () => busyListeners.delete(l);
}
