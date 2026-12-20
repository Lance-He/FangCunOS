/*
 * pos_ui canvas: allocation and drawing primitives (M2 spec §5.1).
 *
 * Packed 4-bit gray, two pixels per byte, even x in the low nibble. Every primitive
 * clips to the canvas. Shapes use integer arithmetic only (pixel centres, square
 * roots by pos_ui_isqrt()); intermediate values are 64-bit so no input can overflow.
 */
#include <stdlib.h>
#include <string.h>

#include "pos_ui_internal.h"
#include "pos_ui_sys.h"

/* ---- Allocator ---- */

static void* default_alloc(size_t size) {
    return malloc(size);
}

static void default_free(void* ptr) {
    free(ptr);
}

static PosUiAllocFn s_alloc = default_alloc;
static PosUiFreeFn s_free = default_free;

void pos_ui_set_allocator(PosUiAllocFn alloc, PosUiFreeFn free_fn) {
    if (alloc == NULL || free_fn == NULL) {
        s_alloc = default_alloc;
        s_free = default_free;
    } else {
        s_alloc = alloc;
        s_free = free_fn;
    }
}

void* pos_ui_alloc(size_t size) {
    return s_alloc(size == 0 ? 1 : size);
}

void pos_ui_free(void* ptr) {
    if (ptr != NULL) s_free(ptr);
}

/* ---- Helpers ---- */

uint32_t pos_ui_isqrt(uint64_t v) {
    uint64_t res = 0;
    uint64_t bit = (uint64_t)1 << 62;
    while (bit > v) bit >>= 2;
    while (bit != 0) {
        if (v >= res + bit) {
            v -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)res;
}

static int64_t clamp64(int64_t v, int64_t lo, int64_t hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

/// floor(a / b) for b > 0.
static int64_t floor_div(int64_t a, int64_t b) {
    int64_t q = a / b;
    if ((a % b != 0) && (a < 0)) q--;
    return q;
}

/// ceil(a / b) for b > 0.
static int64_t ceil_div(int64_t a, int64_t b) {
    return -floor_div(-a, b);
}

/// a / b rounded to nearest, b > 0.
static int64_t round_div(int64_t a, int64_t b) {
    return floor_div(2 * a + b, 2 * b);
}

PosUiClip pos_ui_clip_canvas(const PosCanvas* canvas) {
    PosUiClip c = {0, 0, canvas->width, canvas->height};
    return c;
}

static PosUiClip clip_rect64(const PosCanvas* canvas, int64_t x, int64_t y, int64_t w, int64_t h) {
    PosUiClip c = {0, 0, 0, 0};
    if (w <= 0 || h <= 0) return c;
    c.x0 = (int)clamp64(x, 0, canvas->width);
    c.y0 = (int)clamp64(y, 0, canvas->height);
    c.x1 = (int)clamp64(x + w, 0, canvas->width);
    c.y1 = (int)clamp64(y + h, 0, canvas->height);
    if (c.x0 >= c.x1 || c.y0 >= c.y1) c.x0 = c.x1 = c.y0 = c.y1 = 0;
    return c;
}

PosUiClip pos_ui_clip_rect(const PosCanvas* canvas, int x, int y, int w, int h) {
    return clip_rect64(canvas, x, y, w, h);
}

/// Fill [x0, x1) of row y; arguments already inside the canvas.
static void fill_span_raw(PosCanvas* c, int y, int x0, int x1, uint8_t g) {
    if (x0 >= x1) return;
    uint8_t* row = c->data + (size_t)y * (size_t)c->stride;
    int x = x0;
    if (x & 1) {
        pos_ui_px_set(c, x, y, g);
        x++;
    }
    const int bytes = (x1 - x) / 2;
    if (bytes > 0) {
        memset(row + (x >> 1), (int)(g | (g << 4)), (size_t)bytes);
        x += bytes * 2;
    }
    if (x < x1) pos_ui_px_set(c, x, y, g);
}

/// Fill [x0, x1) of row y, clipped to the canvas.
static void fill_span(PosCanvas* c, int64_t y, int64_t x0, int64_t x1, uint8_t g) {
    if (y < 0 || y >= c->height) return;
    x0 = clamp64(x0, 0, c->width);
    x1 = clamp64(x1, 0, c->width);
    fill_span_raw(c, (int)y, (int)x0, (int)x1, g);
}

static void fill_rect64(PosCanvas* c, int64_t x, int64_t y, int64_t w, int64_t h, uint8_t g) {
    const PosUiClip k = clip_rect64(c, x, y, w, h);
    for (int py = k.y0; py < k.y1; py++) fill_span_raw(c, py, k.x0, k.x1, g);
}

/* ---- Canvas ---- */

PosCanvas* pos_canvas_alloc(int width, int height) {
    if (width <= 0 || height <= 0 || width > POS_UI_CANVAS_MAX_SIDE || height > POS_UI_CANVAS_MAX_SIDE) {
        return NULL;
    }
    const int stride = (width + 1) / 2;
    const size_t bytes = (size_t)stride * (size_t)height;
    PosCanvas* c = (PosCanvas*)pos_ui_alloc(sizeof(PosCanvas) + bytes);
    if (c == NULL) return NULL;
    c->width = width;
    c->height = height;
    c->stride = stride;
    c->data = (uint8_t*)(c + 1);
    memset(c->data, 0xFF, bytes);
    return c;
}

void pos_canvas_free(PosCanvas* canvas) {
    pos_ui_free(canvas);
}

const uint8_t* pos_canvas_data(const PosCanvas* canvas) {
    return canvas != NULL ? canvas->data : NULL;
}

int pos_canvas_stride(const PosCanvas* canvas) {
    return canvas != NULL ? canvas->stride : 0;
}

int pos_canvas_width(const PosCanvas* canvas) {
    return canvas != NULL ? canvas->width : 0;
}

int pos_canvas_height(const PosCanvas* canvas) {
    return canvas != NULL ? canvas->height : 0;
}

void pos_canvas_clear(PosCanvas* canvas, uint8_t gray) {
    if (canvas == NULL) return;
    gray = pos_ui_clamp_gray(gray);
    memset(canvas->data, (int)(gray | (gray << 4)), (size_t)canvas->stride * (size_t)canvas->height);
}

void pos_canvas_pixel(PosCanvas* canvas, int x, int y, uint8_t gray) {
    if (canvas == NULL || x < 0 || y < 0 || x >= canvas->width || y >= canvas->height) return;
    pos_ui_px_set(canvas, x, y, pos_ui_clamp_gray(gray));
}

uint8_t pos_canvas_get_pixel(const PosCanvas* canvas, int x, int y) {
    if (canvas == NULL || x < 0 || y < 0 || x >= canvas->width || y >= canvas->height) return POS_GRAY_WHITE;
    return pos_ui_px_get(canvas, x, y);
}

void pos_canvas_fill_rect(PosCanvas* canvas, int x, int y, int w, int h, uint8_t gray) {
    if (canvas == NULL) return;
    fill_rect64(canvas, x, y, w, h, pos_ui_clamp_gray(gray));
}

void pos_canvas_rect(PosCanvas* canvas, int x, int y, int w, int h, int thickness, uint8_t gray) {
    if (canvas == NULL || w <= 0 || h <= 0) return;
    const uint8_t g = pos_ui_clamp_gray(gray);
    const int64_t t = thickness;
    if (t <= 0 || 2 * t >= w || 2 * t >= h) {
        fill_rect64(canvas, x, y, w, h, g);
        return;
    }
    fill_rect64(canvas, x, y, w, t, g);                         // top
    fill_rect64(canvas, x, (int64_t)y + h - t, w, t, g);        // bottom
    fill_rect64(canvas, x, (int64_t)y + t, t, h - 2 * t, g);    // left
    fill_rect64(canvas, (int64_t)x + w - t, (int64_t)y + t, t, h - 2 * t, g);  // right
}

/*
 * Pixels cut off at the start of row `j` (0..h-1) of a rounded rectangle of height h
 * and corner radius r. A pixel is inside when its centre is inside the corner circle;
 * in doubled units the circle has radius 2r and the row centre is 2r - 2k - 1 away.
 */
static int64_t round_inset(int64_t r, int64_t j, int64_t h) {
    if (r <= 0) return 0;
    int64_t k;
    if (j < r) {
        k = j;
    } else if (j >= h - r) {
        k = h - 1 - j;
    } else {
        return 0;
    }
    const int64_t dy2 = 2 * r - 2 * k - 1;
    const int64_t q = (int64_t)pos_ui_isqrt((uint64_t)(4 * r * r - dy2 * dy2));
    const int64_t gap = 2 * r - 1 - q;
    return gap > 0 ? (gap + 1) / 2 : 0;
}

void pos_canvas_round_rect(PosCanvas* canvas, int x, int y, int w, int h, int radius, int thickness,
                           uint8_t gray) {
    if (canvas == NULL || w <= 0 || h <= 0) return;
    const uint8_t g = pos_ui_clamp_gray(gray);
    int64_t r = radius < 0 ? 0 : radius;
    const int64_t rmax = (w < h ? w : h) / 2;
    if (r > rmax) r = rmax;
    const int64_t t = thickness;
    const bool filled = t <= 0 || 2 * t >= w || 2 * t >= h;
    const int64_t ri = r - t > 0 ? r - t : 0;
    const int64_t iw = w - 2 * t;
    const int64_t ih = h - 2 * t;

    const int64_t j0 = clamp64(-(int64_t)y, 0, h);
    const int64_t j1 = clamp64((int64_t)canvas->height - y, 0, h);
    for (int64_t j = j0; j < j1; j++) {
        const int64_t py = (int64_t)y + j;
        const int64_t oi = round_inset(r, j, h);
        const int64_t ol = (int64_t)x + oi;
        const int64_t orr = (int64_t)x + w - oi;
        const int64_t jj = j - t;
        if (filled || jj < 0 || jj >= ih) {
            fill_span(canvas, py, ol, orr, g);
        } else {
            const int64_t ii = round_inset(ri, jj, ih);
            const int64_t il = (int64_t)x + t + ii;
            const int64_t ir = (int64_t)x + t + iw - ii;
            fill_span(canvas, py, ol, il, g);
            fill_span(canvas, py, ir, orr, g);
        }
    }
}

void pos_canvas_circle(PosCanvas* canvas, int cx, int cy, int r, int thickness, uint8_t gray) {
    if (canvas == NULL || r < 0) return;
    const uint8_t g = pos_ui_clamp_gray(gray);
    const int64_t R = r;
    const int64_t r2 = R * R + R;  // "+ r" rounds the outline to look round at small radii
    const int64_t ri = (thickness <= 0 || thickness > r) ? -1 : R - thickness;
    const int64_t ri2 = ri * ri + ri;
    const int64_t dy0 = clamp64(-(int64_t)cy, -R, R + 1);
    const int64_t dy1 = clamp64((int64_t)canvas->height - cy, -R, R + 1);
    for (int64_t dy = dy0; dy < dy1; dy++) {
        const int64_t py = (int64_t)cy + dy;
        const int64_t oh = (int64_t)pos_ui_isqrt((uint64_t)(r2 - dy * dy));
        if (ri < 0 || dy > ri || dy < -ri) {
            fill_span(canvas, py, (int64_t)cx - oh, (int64_t)cx + oh + 1, g);
        } else {
            const int64_t ihw = (int64_t)pos_ui_isqrt((uint64_t)(ri2 - dy * dy));
            fill_span(canvas, py, (int64_t)cx - oh, (int64_t)cx - ihw, g);
            fill_span(canvas, py, (int64_t)cx + ihw + 1, (int64_t)cx + oh + 1, g);
        }
    }
}

/*
 * Convex polygon in 1/256 pixel units. A pixel is filled when its centre (x * 256,
 * y * 256) lies in the half-open span [left, right) of its row, rows in [ymin, ymax).
 */
typedef struct {
    int64_t x;
    int64_t y;
} Pt;

static void fill_convex(PosCanvas* c, const Pt* p, int n, uint8_t g) {
    int64_t ymin = p[0].y;
    int64_t ymax = p[0].y;
    for (int i = 1; i < n; i++) {
        if (p[i].y < ymin) ymin = p[i].y;
        if (p[i].y > ymax) ymax = p[i].y;
    }
    const int64_t row0 = clamp64(ceil_div(ymin, 256), 0, c->height);
    const int64_t row1 = clamp64(ceil_div(ymax, 256), 0, c->height);
    for (int64_t row = row0; row < row1; row++) {
        const int64_t Y = row * 256;
        int64_t xl = INT64_MAX;
        int64_t xr = INT64_MIN;
        for (int i = 0; i < n; i++) {
            const Pt a = p[i];
            const Pt b = p[(i + 1) % n];
            if (a.y == b.y) continue;
            const int64_t lo = a.y < b.y ? a.y : b.y;
            const int64_t hi = a.y < b.y ? b.y : a.y;
            if (Y < lo || Y > hi) continue;
            const int64_t xi = a.x + floor_div((Y - a.y) * (b.x - a.x), b.y - a.y);
            if (xi < xl) xl = xi;
            if (xi > xr) xr = xi;
        }
        if (xl > xr) continue;
        fill_span(c, row, ceil_div(xl, 256), ceil_div(xr, 256), g);
    }
}

void pos_canvas_line(PosCanvas* canvas, int x0, int y0, int x1, int y1, int thickness, uint8_t gray) {
    if (canvas == NULL) return;
    const uint8_t g = pos_ui_clamp_gray(gray);
    // Coordinates are clamped to the int16 range used by PosRect; beyond that only
    // the slope of a line that is almost entirely off-canvas would change.
    const int64_t X0 = clamp64(x0, -32768, 32767) * 256;
    const int64_t Y0 = clamp64(y0, -32768, 32767) * 256;
    const int64_t X1 = clamp64(x1, -32768, 32767) * 256;
    const int64_t Y1 = clamp64(y1, -32768, 32767) * 256;
    const int64_t t = clamp64(thickness, 1, 4096);
    const int64_t half = t * 128;  // t / 2 in 1/256 px

    const int64_t dx = (X1 - X0) / 256;
    const int64_t dy = (Y1 - Y0) / 256;
    int64_t ex = half;  // half a thickness along the line (square caps)
    int64_t ey = 0;
    if (dx != 0 || dy != 0) {
        const int64_t len = (int64_t)pos_ui_isqrt((uint64_t)(dx * dx + dy * dy) << 16);  // length * 256
        ex = round_div(dx * half * 256, len);
        ey = round_div(dy * half * 256, len);
    }
    const int64_t nx = -ey;  // half a thickness across the line
    const int64_t ny = ex;
    const Pt quad[4] = {
        {X0 - ex + nx, Y0 - ey + ny},
        {X0 - ex - nx, Y0 - ey - ny},
        {X1 + ex - nx, Y1 + ey - ny},
        {X1 + ex + nx, Y1 + ey + ny},
    };
    fill_convex(canvas, quad, 4, g);
}

void pos_canvas_invert_rect(PosCanvas* canvas, int x, int y, int w, int h) {
    if (canvas == NULL) return;
    const PosUiClip k = pos_ui_clip_rect(canvas, x, y, w, h);
    for (int py = k.y0; py < k.y1; py++) {
        uint8_t* row = canvas->data + (size_t)py * (size_t)canvas->stride;
        int px = k.x0;
        // 15 - g == g ^ 15 for 4-bit values, so whole bytes invert with ^ 0xFF.
        if ((px & 1) && px < k.x1) {
            row[px >> 1] ^= 0xF0;
            px++;
        }
        for (; px + 1 < k.x1; px += 2) row[px >> 1] ^= 0xFF;
        if (px < k.x1) row[px >> 1] ^= 0x0F;
    }
}

void pos_canvas_bitmap_g4(PosCanvas* canvas, int x, int y, int w, int h, const uint8_t* data) {
    if (canvas == NULL || data == NULL || w <= 0 || h <= 0) return;
    const size_t src_stride = ((size_t)w + 1) / 2;
    const PosUiClip k = pos_ui_clip_rect(canvas, x, y, w, h);
    for (int py = k.y0; py < k.y1; py++) {
        const uint8_t* src = data + (size_t)(py - y) * src_stride;
        int px = k.x0;
        if ((x & 1) == 0) {
            // Source and destination nibbles line up: copy whole bytes.
            if ((px & 1) && px < k.x1) {
                const int sx = px - x;
                pos_ui_px_set(canvas, px, py, (uint8_t)(src[sx >> 1] >> 4));
                px++;
            }
            const int bytes = (k.x1 - px) / 2;
            if (bytes > 0) {
                memcpy(canvas->data + (size_t)py * (size_t)canvas->stride + (size_t)(px >> 1),
                       src + ((px - x) >> 1), (size_t)bytes);
                px += bytes * 2;
            }
        }
        for (; px < k.x1; px++) {
            const int sx = px - x;
            const uint8_t b = src[sx >> 1];
            pos_ui_px_set(canvas, px, py, (sx & 1) ? (uint8_t)(b >> 4) : (uint8_t)(b & 0x0F));
        }
    }
}

/* ---- Save / restore (M3, system dialog) ---- */

size_t pos_canvas_rect_bytes(int w, int h) {
    if (w <= 0 || h <= 0) return 0;
    return (((size_t)w + 1) / 2) * (size_t)h;
}

void pos_canvas_copy_rect(const PosCanvas* canvas, PosRect rect, uint8_t* out) {
    if (out == NULL || rect.w <= 0 || rect.h <= 0) return;
    const size_t stride = ((size_t)rect.w + 1) / 2;
    memset(out, 0xFF, stride * (size_t)rect.h);  // outside the canvas reads as white
    if (canvas == NULL) return;
    const PosUiClip k = pos_ui_clip_rect(canvas, rect.x, rect.y, rect.w, rect.h);
    for (int py = k.y0; py < k.y1; py++) {
        uint8_t* dst = out + (size_t)(py - rect.y) * stride;
        int px = k.x0;
        if ((rect.x & 1) == 0) {
            // Nibbles line up: copy whole bytes.
            if ((px & 1) && px < k.x1) {
                const int sx = px - rect.x;
                dst[sx >> 1] = (uint8_t)((dst[sx >> 1] & 0x0F) | (uint8_t)(pos_ui_px_get(canvas, px, py) << 4));
                px++;
            }
            const int bytes = (k.x1 - px) / 2;
            if (bytes > 0) {
                memcpy(dst + ((px - rect.x) >> 1),
                       canvas->data + (size_t)py * (size_t)canvas->stride + (size_t)(px >> 1), (size_t)bytes);
                px += bytes * 2;
            }
        }
        for (; px < k.x1; px++) {
            const int sx = px - rect.x;
            const uint8_t v = pos_ui_px_get(canvas, px, py);
            uint8_t* b = &dst[sx >> 1];
            *b = (sx & 1) ? (uint8_t)((*b & 0x0F) | (uint8_t)(v << 4)) : (uint8_t)((*b & 0xF0) | v);
        }
    }
}

void pos_canvas_paste_rect(PosCanvas* canvas, PosRect rect, const uint8_t* data) {
    pos_canvas_bitmap_g4(canvas, rect.x, rect.y, rect.w, rect.h, data);
}
