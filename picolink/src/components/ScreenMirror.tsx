import { useEffect, useRef, useState } from "react";
import { useScreen } from "../hooks/useScreen";
import { PicoKeys, PicoScreen } from "./PicoBody";
import { Icon } from "./ui/Icon";

export interface MirrorStatus {
  frameId: number;
  /** 最近一次按键 / 点击到新帧出现的时间（毫秒） */
  latencyMs: number | null;
  inputError: string | null;
  frameError: string | null;
}

/**
 * 连上设备时机身里的东西：屏幕区的实时镜像（含锁屏、断线遮罩）和下巴上的三个键。
 * 屏幕区固定 342×608 设计像素 = 684×1216 的 ½。uiN：1 设计像素 = uiN 物理像素（见 ui/scale.ts）：
 *   - uiN = 1：画布 684×1216 缩到 342×608 物理像素，正好 ½。用浏览器的平滑缩放（2×2 求平均），1 像素的细线变灰但不会丢；
 *   - uiN = 2：正好 1:1；
 *   - uiN = 3：1.5 倍，按最近邻放大。
 */
export function ScreenMirror({ offline, uiN, onStatus }: { offline: boolean; uiN: number; onStatus: (s: MirrorStatus) => void }) {
  const s = useScreen();
  const st = s.state;

  // ---- 延迟：发出输入 → 下一帧出现
  const pending = useRef<{ t0: number; frame: number } | null>(null);
  const [latency, setLatency] = useState<number | null>(null);
  useEffect(() => {
    const p = pending.current;
    if (p && st.frameId !== p.frame) {
      setLatency(performance.now() - p.t0);
      pending.current = null;
    }
  }, [st.frameId]);
  useEffect(
    () => onStatus({ frameId: st.frameId, latencyMs: latency, inputError: s.inputError, frameError: s.frameError }),
    [st.frameId, latency, s.inputError, s.frameError, onStatus],
  );
  const mark = () => {
    pending.current = { t0: performance.now(), frame: st.frameId };
  };

  let overlay: "offline" | "wait" | "locked" | null = null;
  if (offline) overlay = "offline";
  else if (!st.hasFrame) overlay = "wait";
  else if (st.locked) overlay = "locked";

  return (
    <>
      <PicoScreen>
        <canvas
          ref={s.setCanvas}
          width={684}
          height={1216}
          className="mirror-canvas"
          style={{ imageRendering: uiN === 1 ? "auto" : "pixelated" }}
          title="点击画面会作为触摸发给设备"
          onClick={(e) => {
            if (overlay) return;
            mark();
            s.tapAt(e.clientX, e.clientY, e.currentTarget.getBoundingClientRect());
          }}
        />
        {overlay === "offline" && (
          <div className="mirror-overlay dither-50">
            <div className="overlay-box">
              <Icon name="wifi" size={32} />
              <span className="blink">正在重连…</span>
            </div>
          </div>
        )}
        {overlay === "wait" && (
          <div className="mirror-overlay dither-12">
            <div className="overlay-box">
              <span className="dots">正在获取画面</span>
            </div>
          </div>
        )}
        {overlay === "locked" && (
          <div className="mirror-overlay dither-50">
            <div className="overlay-box">
              <Icon name="lock" size={48} />
              <span>设备已锁屏</span>
              <span>请在设备上按键解锁</span>
            </div>
          </div>
        )}
      </PicoScreen>
      <PicoKeys
        disabled={offline || st.locked}
        onPress={(key, long) => {
          mark();
          s.key(key, long);
        }}
      />
    </>
  );
}
