import { useCallback, useEffect, useRef, useState } from "react";
import { api, errText, events } from "../api/picolink";
import type { FramePayload } from "../api/types";

export interface ScreenState {
  frameId: number;
  w: number;
  h: number;
  locked: boolean;
  appRunning: boolean;
  hasFrame: boolean;
}

/** 4 bit 灰度（0..15）→ RGBA，画到 canvas */
function draw(canvas: HTMLCanvasElement, f: FramePayload) {
  if (canvas.width !== f.w || canvas.height !== f.h) {
    canvas.width = f.w;
    canvas.height = f.h;
  }
  const ctx = canvas.getContext("2d");
  if (!ctx) return;
  const bin = atob(f.data);
  const img = ctx.createImageData(f.w, f.h);
  const out = img.data;
  const n = Math.min(bin.length, f.w * f.h);
  for (let i = 0, o = 0; i < n; i++, o += 4) {
    const g = bin.charCodeAt(i) * 17; // 0..15 → 0..255
    out[o] = g;
    out[o + 1] = g;
    out[o + 2] = g;
    out[o + 3] = 255;
  }
  ctx.putImageData(img, 0, 0);
}

/** 镜像画面：接收 frame 事件；点击换算成逻辑坐标 */
export function useScreen() {
  const canvasRef = useRef<HTMLCanvasElement | null>(null);
  const last = useRef<FramePayload | null>(null);
  const [state, setState] = useState<ScreenState>({ frameId: 0, w: 684, h: 1216, locked: false, appRunning: false, hasFrame: false });
  const [inputError, setInputError] = useState<string | null>(null);
  const [frameError, setFrameError] = useState<string | null>(null);

  useEffect(() => {
    const un1 = events.frame((f) => {
      last.current = f;
      if (canvasRef.current) draw(canvasRef.current, f);
      setFrameError(null);
      setState({ frameId: f.id, w: f.w, h: f.h, locked: f.locked, appRunning: f.app_running, hasFrame: true });
    });
    const un2 = events.frameError((m) => setFrameError(m));
    return () => {
      un1.then((f) => f());
      un2.then((f) => f());
    };
  }, []);

  // canvas 重新挂载时补画最后一帧
  const setCanvas = useCallback((el: HTMLCanvasElement | null) => {
    canvasRef.current = el;
    if (el && last.current) draw(el, last.current);
  }, []);

  const run = useCallback(async (p: Promise<void>) => {
    try {
      await p;
      setInputError(null);
    } catch (e) {
      setInputError(errText(e));
    }
  }, []);

  const tapAt = useCallback(
    (clientX: number, clientY: number, rect: DOMRect) => {
      const x = Math.floor(((clientX - rect.left) / rect.width) * state.w);
      const y = Math.floor(((clientY - rect.top) / rect.height) * state.h);
      if (x < 0 || y < 0 || x >= state.w || y >= state.h) return;
      run(api.tap(x, y));
    },
    [state.w, state.h, run],
  );

  const key = useCallback((k: "left" | "middle" | "right", long: boolean) => run(api.key(k, long)), [run]);

  return { setCanvas, state, tapAt, key, inputError, frameError };
}
