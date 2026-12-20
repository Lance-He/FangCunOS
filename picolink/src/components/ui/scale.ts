import { useEffect, useRef, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { getCurrentWebview } from "@tauri-apps/api/webview";
import { currentMonitor, getCurrentWindow, PhysicalSize } from "@tauri-apps/api/window";
import { WINDOW, windowRects } from "../../device/pico_shape";

/**
 * 高 DPI 下像素不糊、异形窗口的边不错位
 * ------------------------------------
 * 界面按“设计像素”写：字号 12/24/36/48，形状坐标都是整数（见 device/pico_shape.ts）。
 *
 * 系统缩放是 s（100% → 1，125% → 1.25，150% → 1.5 …）。选一个整数 n，把 WebView 的缩放设成 n / s
 * （Tauri 的 webview.setZoom，相当于浏览器缩放）。这样页面里的 devicePixelRatio 正好是整数 n，
 * 1 个设计像素 = n 个物理像素：
 *   - 窗口大小 = 形状外接矩形 × n（物理像素），窗口区域 = 形状矩形 × n，和画出来的边一一对齐；
 *   - 像素字体、阶梯边角、网点都落在整像素上，不会被插值；
 *   - 屏幕区 342×608 设计像素 = 342n×608n 物理像素：n=1 时镜像正好 ½，n=2 时正好 1:1。
 * 自动档取 round(s)（150% → 2），这块显示器的工作区放不下就退到 floor(s)，至少 1。设置里可以固定 1×/2×/3×，
 * 放不下的档位不能选。
 *
 * 为什么不直接用 1.5 倍：12 px 的像素字会变成 18 px，每个字体像素占 1.5 个物理像素，字会糊；
 * 镜像 684 → 513 物理像素也不是整数比。宁可窗口小一点（150% 屏放不下 2× 时按 1× 显示），也保证清晰、不错位。
 */

/** physW/physH：显示器工作区（不含任务栏）的物理像素尺寸 */
export function scaleFits(n: number, physW: number, physH: number): boolean {
  return n === 1 || (physW >= WINDOW.w * n && physH >= WINDOW.h * n);
}

/** 固定档位放不下时不用它（否则窗口会比屏幕还大），按自动档算 */
export function pickScale(s: number, physW: number, physH: number, pref: "auto" | 1 | 2 | 3): number {
  const fits = (n: number) => scaleFits(n, physW, physH);
  if (pref !== "auto" && fits(pref)) return pref;
  const r = Math.max(1, Math.round(s));
  if (fits(r)) return r;
  return Math.max(1, Math.floor(s));
}

/** 开发用：localStorage 里设 picolink.ui.debugScale = 2，不管放不放得下都用 2×（tools/ui_shots.py 测对齐用） */
function debugScale(): number | null {
  try {
    const v = Number(localStorage.getItem("picolink.ui.debugScale"));
    return v === 1 || v === 2 || v === 3 ? v : null;
  } catch {
    return null;
  }
}

export interface UiScale {
  /** 系统缩放（窗口的 scaleFactor） */
  dpr: number;
  /** 1 设计像素 = n 物理像素 */
  n: number;
  /** WebView 缩放 = n / dpr */
  zoom: number;
  /** 这块显示器放得下的档位 */
  allowed: (n: 1 | 2 | 3) => boolean;
}

export function useUiScale(pref: "auto" | 1 | 2 | 3): UiScale {
  const [sys, setSys] = useState<{ s: number; w: number; h: number } | null>(null);

  // 系统缩放和显示器尺寸来自窗口（不受 WebView 缩放影响）
  useEffect(() => {
    const win = getCurrentWindow();
    let alive = true;
    const read = async () => {
      try {
        const s = await win.scaleFactor();
        const m = await currentMonitor();
        const w = m?.workArea.size.width ?? window.screen.width * s;
        const h = m?.workArea.size.height ?? window.screen.height * s;
        if (alive) setSys((old) => (old && old.s === s && old.w === w && old.h === h ? old : { s, w, h }));
      } catch {
        if (alive) setSys((old) => old ?? { s: 1, w: 1920, h: 1080 });
      }
    };
    read();
    const un1 = win.onScaleChanged(read);
    const un2 = win.onMoved(read); // 拖到另一块显示器
    return () => {
      alive = false;
      un1.then((f) => f());
      un2.then((f) => f());
    };
  }, []);

  const s = sys?.s ?? 1;
  const n = sys ? (debugScale() ?? pickScale(s, sys.w, sys.h, pref)) : 1;
  const zoom = n / s;
  const centered = useRef(false);

  // WebView 缩放 → 窗口大小 → 窗口区域，按这个顺序；只在 n 或系统缩放变了时做
  useEffect(() => {
    if (!sys) return;
    (async () => {
      const win = getCurrentWindow();
      try {
        await getCurrentWebview().setZoom(zoom);
        await win.setSize(new PhysicalSize(WINDOW.w * n, WINDOW.h * n));
        if (!centered.current) {
          centered.current = true;
          await win.center();
        }
        await applyShape(n);
      } catch (e) {
        console.error("设置异形窗口失败", e);
      }
    })();
    // sys 的宽高变化（拖到别的显示器）只影响 n；n 不变时不用重设
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [n, zoom, sys !== null]);

  return { dpr: s, n, zoom, allowed: (k) => (sys ? scaleFits(k, sys.w, sys.h) : k === 1) };
}

/** 把形状矩形换算成物理像素交给 Rust（SetWindowRgn） */
export function applyShape(n: number): Promise<void> {
  const rects = windowRects().map(([x, y, w, h]) => [x * n, y * n, w * n, h * n]);
  return invoke("set_window_shape", { rects });
}
