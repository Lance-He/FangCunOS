import { useRef, useState, type ReactNode } from "react";
import { inset, moved, PICO, stairPoints, WINDOW, type StairBox } from "../device/pico_shape";
import { Icon } from "./ui/Icon";

/**
 * 整个窗口的“实物图”：纸片面板（在下）+ 白色 Pico 机身（在上）+ 卡扣。
 * 全部从 device/pico_shape.ts 算出来，和窗口区域是同一份数据。
 * SVG 不接收鼠标；下面垫一层 data-tauri-drag-region，按住机身外壳就能拖动窗口。
 */
export function PicoArt({ led }: { led: "on" | "blink" | "off" }) {
  const { body, panel, shadow, line, bevel, screen, frame, clasps } = PICO;
  return (
    <>
      {/* 拖动层：机身外接矩形。屏幕和按键盖在它上面，自己接收鼠标 */}
      <div className="drag-body" data-tauri-drag-region style={{ left: body.x, top: body.y, width: body.w, height: body.h }} />
      <svg className="pico-art" width={WINDOW.w} height={WINDOW.h} viewBox={`0 0 ${WINDOW.w} ${WINDOW.h}`} shapeRendering="crispEdges" aria-hidden>
        {/* 面板 */}
        <Stair b={moved(panel, shadow, shadow)} fill="var(--ink)" />
        <Stair b={panel} fill="var(--ink)" />
        <Stair b={inset(panel, line)} fill="var(--paper)" />
        {/* 机身 */}
        <Stair b={moved(body, shadow, shadow)} fill="var(--ink)" />
        <Stair b={body} fill="var(--ink)" />
        <Stair b={inset(body, line)} fill="var(--paper-2)" />
        <Stair b={inset(body, line + bevel)} fill="var(--body)" />
        {/* 屏框 */}
        <rect x={screen.x - frame} y={screen.y - frame} width={screen.w + 2 * frame} height={screen.h + 2 * frame} fill="var(--ink-2)" />
        {/* 卡扣 */}
        {clasps.map((c, i) => (
          <g key={i}>
            <rect x={c.x} y={c.y} width={c.w} height={c.h} fill="var(--ink)" />
            <rect x={c.x + line} y={c.y + line} width={c.w - 2 * line} height={c.h - 2 * line} fill="var(--paper-2)" />
            <rect x={c.x + line} y={c.y + c.h / 2 - 1} width={c.w - 2 * line} height={2} fill="var(--ink-2)" />
          </g>
        ))}
        {/* 灯：连上时实心，重连时闪，没连时空心 */}
        <rect
          className={led === "blink" ? "blink" : undefined}
          x={PICO.led.x}
          y={PICO.led.y}
          width={PICO.led.size}
          height={PICO.led.size}
          fill={led === "off" ? "var(--paper-2)" : "var(--ink)"}
          stroke={led === "off" ? "var(--ink-3)" : "none"}
          strokeWidth={led === "off" ? 1 : 0}
        />
      </svg>
    </>
  );
}

function Stair({ b, fill }: { b: StairBox; fill: string }) {
  return <polygon points={stairPoints(b)} fill={fill} />;
}

/** 屏幕区：正好 342×608，内容由调用方给（镜像、待机画面、配对提示） */
export function PicoScreen({ children }: { children: ReactNode }) {
  const { screen } = PICO;
  return (
    <div className="pico-screen" style={{ left: screen.x, top: screen.y, width: screen.w, height: screen.h }}>
      {children}
    </div>
  );
}

/* ---------------------------------------------------------------- 实体按键 */

export type KeyId = "left" | "middle" | "right";

const LONG_MS = 800;
/** 长按进度的格数：每 100 ms 一格，8 格正好 0.8 秒 */
const HOLD_CELLS = 8;
const KEY_TEXT: Record<KeyId, string> = { left: "左键", middle: "中键", right: "右键" };

/** 下巴上的三个凸起胶囊键。disabled 时照样画出来（实物），只是按不动 */
export function PicoKeys({ disabled, onPress }: { disabled: boolean; onPress: (k: KeyId, long: boolean) => void }) {
  return (
    <>
      {PICO.keys.items.map((it) => (
        <HoldKey key={it.id} id={it.id as KeyId} x={it.x} w={it.w} disabled={disabled} onPress={onPress} />
      ))}
    </>
  );
}

function HoldKey({ id, x, w, disabled, onPress }: { id: KeyId; x: number; w: number; disabled: boolean; onPress: (k: KeyId, long: boolean) => void }) {
  const { y, h, corner, lift } = PICO.keys;
  const down = useRef<number | null>(null);
  const [pressed, setPressed] = useState(false);
  const cap: StairBox = { x: 0, y: 0, w, h, corner };

  const end = (send: boolean) => {
    if (down.current != null && send) onPress(id, Date.now() - down.current >= LONG_MS);
    down.current = null;
    setPressed(false);
  };

  return (
    <button
      className={`pico-key ${pressed ? "is-down" : ""}`}
      style={{ left: x, top: y, width: w, height: h + lift }}
      disabled={disabled}
      title={disabled ? `${KEY_TEXT[id]}（连上设备后可用）` : `${KEY_TEXT[id]}（按住 0.8 秒为长按）`}
      aria-label={KEY_TEXT[id]}
      onPointerDown={(e) => {
        if (disabled) return;
        e.currentTarget.setPointerCapture(e.pointerId);
        down.current = Date.now();
        setPressed(true);
      }}
      onPointerUp={() => end(true)}
      onPointerCancel={() => end(false)}
    >
      <svg width={w} height={h + lift} viewBox={`0 0 ${w} ${h + lift}`} shapeRendering="crispEdges" aria-hidden>
        {/* 凸起：下面露出 lift 高的深色边；按下时整个键沉下去，边看不见 */}
        {!pressed && <Stair b={moved(cap, 0, lift)} fill="var(--ink-2)" />}
        <g transform={pressed ? `translate(0 ${lift})` : undefined}>
          <Stair b={cap} fill="var(--ink)" />
          <Stair b={inset(cap, PICO.line)} fill={pressed ? "var(--ink)" : "var(--body)"} />
        </g>
      </svg>
      <span className="pico-key-face" style={{ top: pressed ? lift : 0, height: h }}>
        <Icon name={id === "middle" ? "keyRing" : "keyBar"} />
      </span>
      {pressed && (
        <i className="hold-fill" style={{ top: lift + h - 10 }} aria-hidden>
          {Array.from({ length: HOLD_CELLS }, (_, i) => (
            <b key={i} style={{ animationDelay: `${((i + 1) * LONG_MS) / HOLD_CELLS}ms` }} />
          ))}
        </i>
      )}
    </button>
  );
}
