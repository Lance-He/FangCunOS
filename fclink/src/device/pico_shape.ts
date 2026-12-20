/**
 * 异形窗口的形状：唯一的一份数据
 * ==============================
 * 白色 Pico 机身 + 从机身右边抽出来的纸片面板。
 * 前端画图（components/PicoBody.tsx）和窗口区域（Rust 的 SetWindowRgn，见 src-tauri/src/window_shape.rs）
 * 都从这里算，所以画出来的边和窗口的边永远对齐。
 *
 * 单位是设计像素（CSS px）。界面按整数倍 n 显示（1 设计像素 = n 物理像素，见 components/ui/scale.ts），
 * 所以这里的数都是整数，阶梯每级 4 px，换算到物理像素后仍然是整数，不会有半个像素。
 *
 * 机身比例按真机：整机 117.5 × 66.2 mm，屏幕 684×1216 @ 297 PPI ≈ 58.5 × 104.0 mm
 * （docs/01_hardware/小纸Pico_硬件详细资料.md）。屏幕按 ½ 显示是 342×608，换算下来约 5.85 px/mm：
 *   机身 ≈ 387 × 687 → 取 390 × 684（4 的倍数）；左右边各 24，上边 24，下巴 52（放三个触摸键）。
 *   高度取 684 而不是 688：窗口高 688，2× 时 1376 物理像素，2560×1440 屏 125% 去掉任务栏后（1380）也放得下。
 * 上下边怎么分是目测的。拿到真机照片或精确尺寸后只改这个文件。
 */

/** 阶梯每级的大小 */
export const STEP = 4;

/**
 * 阶梯圆角的矩形。corner[i] 是从外边往里第 i 行（每行 STEP 高）缩进多少，四个角对称。
 * 例如 [16, 8, 4, 4]：最上一行左右各缩 16，第二行缩 8，第三、四行缩 4，再往下是整行。
 */
export interface StairBox {
  x: number;
  y: number;
  w: number;
  h: number;
  corner: readonly number[];
}

export type Rect = [x: number, y: number, w: number, h: number];

/** 往里缩 d：阶梯形向内平移，每个角的台阶形状不变（只要 d 不超过最短的台阶边） */
export function inset(b: StairBox, d: number): StairBox {
  return { ...b, x: b.x + d, y: b.y + d, w: b.w - 2 * d, h: b.h - 2 * d };
}

export function moved(b: StairBox, dx: number, dy: number): StairBox {
  return { ...b, x: b.x + dx, y: b.y + dy };
}

/** 按行拆成矩形：上面几行台阶 + 中间整块 + 下面几行台阶。用于窗口区域 */
export function stairRects(b: StairBox): Rect[] {
  const k = b.corner.length;
  const out: Rect[] = [];
  for (let i = 0; i < k; i++) out.push([b.x + b.corner[i], b.y + i * STEP, b.w - 2 * b.corner[i], STEP]);
  out.push([b.x, b.y + k * STEP, b.w, b.h - 2 * k * STEP]);
  for (let i = k - 1; i >= 0; i--) out.push([b.x + b.corner[i], b.y + b.h - (i + 1) * STEP, b.w - 2 * b.corner[i], STEP]);
  return out;
}

/** CSS clip-path 用的多边形（相对 (ox, oy)），让方形的 DOM 不盖住阶梯边角 */
export function stairClipPath(b: StairBox, ox: number, oy: number): string {
  const rows = stairRects(b);
  const pts: string[] = [];
  for (const [x, y, w, h] of rows) pts.push(`${x + w - ox}px ${y - oy}px`, `${x + w - ox}px ${y + h - oy}px`);
  for (const [x, y, , h] of [...rows].reverse()) pts.push(`${x - ox}px ${y + h - oy}px`, `${x - ox}px ${y - oy}px`);
  return `polygon(${pts.join(", ")})`;
}

/** 轮廓多边形（顺时针），给 SVG <polygon points>。和 stairRects 覆盖的像素完全相同 */
export function stairPoints(b: StairBox): string {
  const rows = stairRects(b);
  const pts: string[] = [];
  for (const [x, y, w, h] of rows) pts.push(`${x + w},${y}`, `${x + w},${y + h}`); // 右边从上往下
  for (const [x, y, , h] of [...rows].reverse()) pts.push(`${x},${y + h}`, `${x},${y}`); // 左边从下往上
  return pts.join(" ");
}

/* ---------------------------------------------------------------- 参数 */

export const PICO = {
  /** 硬投影（右下） */
  shadow: 4,
  /** 墨黑描边 */
  line: 2,
  /** 描边里面一圈浅灰内倒角线 */
  bevel: 2,

  /** 白色机身 */
  body: { x: 0, y: 0, w: 390, h: 684, corner: [16, 8, 4, 4] } as StairBox,
  /** 屏幕显示区：正好是 684×1216 的 ½ */
  screen: { x: 24, y: 24, w: 342, h: 608 },
  /** 屏幕外的深灰屏框 */
  frame: 4,
  /** 双色灯（上边正中） */
  led: { x: 193, y: 10, size: 4 },

  /** 下巴上的三个触摸键（真机盒子上的 — ○ —），画成凸起的胶囊 */
  keys: {
    y: 641,
    h: 32,
    corner: [8, 4],
    /** 凸起的厚度：下面露出的深色边 */
    lift: 2,
    items: [
      { id: "left", x: 63, w: 80 },
      { id: "middle", x: 167, w: 56 },
      { id: "right", x: 247, w: 80 },
    ],
  },

  /** 纸片面板：比机身顶低 48，左边 8 px 藏在机身下面 */
  panel: { x: 382, y: 48, w: 520, h: 600, corner: [8, 4] } as StairBox,
  /** 面板和机身贴合处的卡扣（跨在机身右边线上） */
  clasps: [
    { x: 382, y: 120, w: 16, h: 20 },
    { x: 382, y: 338, w: 16, h: 20 },
    { x: 382, y: 556, w: 16, h: 20 },
  ],

  /** 面板里面的分区 */
  panelLayout: {
    header: 32,
    status: 24,
    rail: 48,
  },
} as const;

/** 窗口 = 两个形状（含投影）的外接矩形 */
export const WINDOW = {
  w: Math.max(PICO.body.x + PICO.body.w, PICO.panel.x + PICO.panel.w) + PICO.shadow,
  h: Math.max(PICO.body.y + PICO.body.h, PICO.panel.y + PICO.panel.h) + PICO.shadow,
};

/** 面板里能放内容的区域（描边以内，避开藏在机身下的部分和机身的投影） */
export const PANEL_INNER = (() => {
  const p = PICO.panel;
  const left = PICO.body.x + PICO.body.w + PICO.shadow;
  return { x: left, y: p.y + PICO.line, w: p.x + p.w - PICO.line - left, h: p.h - 2 * PICO.line };
})();

/** 窗口里所有不透明的像素（设计像素）：机身、面板、各自的投影、卡扣 */
export function windowRects(): Rect[] {
  const s = PICO.shadow;
  return [
    ...stairRects(moved(PICO.panel, s, s)),
    ...stairRects(PICO.panel),
    ...stairRects(moved(PICO.body, s, s)),
    ...stairRects(PICO.body),
    ...PICO.clasps.map((c): Rect => [c.x, c.y, c.w, c.h]),
  ];
}

/** 一个点是否落在窗口的不透明部分里（测试用） */
export function hitTest(x: number, y: number): boolean {
  return windowRects().some(([rx, ry, rw, rh]) => x >= rx && x < rx + rw && y >= ry && y < ry + rh);
}
