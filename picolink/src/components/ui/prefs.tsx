import { createContext, useCallback, useContext, useEffect, useState, type ReactNode } from "react";
import { IDLE_DEFAULT, isIdleMinutes, type IdleMinutes } from "../../session/idle";

/** 本机偏好，存在 localStorage（和设备、令牌无关） */
export interface UiPrefs {
  /** 切页时反色闪一下（模仿墨水屏全刷），默认开 */
  flash: boolean;
  /** 界面缩放：auto 按屏幕 DPI 自动选；或者固定 1×/2×/3×（1 设计像素 = n 个物理像素） */
  scale: "auto" | 1 | 2 | 3;
  /** 窗口置顶 */
  pin: boolean;
  /** 空闲多少分钟自动断开设备，0 = 关闭（M5.7） */
  idleMin: IdleMinutes;
}

const KEY = "picolink.ui.v1";
const DEFAULTS: UiPrefs = { flash: true, scale: "auto", pin: false, idleMin: IDLE_DEFAULT };

function load(): UiPrefs {
  try {
    const v = JSON.parse(localStorage.getItem(KEY) ?? "{}");
    return {
      flash: typeof v.flash === "boolean" ? v.flash : DEFAULTS.flash,
      scale: v.scale === 1 || v.scale === 2 || v.scale === 3 ? v.scale : "auto",
      pin: v.pin === true,
      idleMin: isIdleMinutes(v.idleMin) ? v.idleMin : DEFAULTS.idleMin,
    };
  } catch {
    return DEFAULTS;
  }
}

const Ctx = createContext<{ prefs: UiPrefs; set: (p: Partial<UiPrefs>) => void }>({ prefs: DEFAULTS, set: () => {} });

export function PrefsProvider({ children }: { children: ReactNode }) {
  const [prefs, setPrefs] = useState<UiPrefs>(load);
  useEffect(() => {
    try {
      localStorage.setItem(KEY, JSON.stringify(prefs));
    } catch {
      /* 存不了就只在本次有效 */
    }
  }, [prefs]);
  const set = useCallback((p: Partial<UiPrefs>) => setPrefs((old) => ({ ...old, ...p })), []);
  return <Ctx.Provider value={{ prefs, set }}>{children}</Ctx.Provider>;
}

export function usePrefs() {
  return useContext(Ctx);
}
