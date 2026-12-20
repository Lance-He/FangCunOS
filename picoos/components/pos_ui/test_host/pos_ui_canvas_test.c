/*
 * Host tests for the pos_ui canvas and primitives (M2 spec §5.1, §5.4).
 *
 * Clipping is checked by drawing each primitive twice: on a small canvas, where it
 * crosses an edge or lies outside, and on a large canvas with the same shape moved
 * inside. The small canvas must equal the matching window of the large one, and
 * the guarded allocator must see no write past the pixel data.
 */
#include <limits.h>
#include <string.h>

#include "pos_test.h"
#include "pos_ui.h"
#include "pos_ui_sys.h"
#include "ui_test_util.h"

#define SW 23  // odd: exercises the padding nibble
#define SH 17
#define OFF 64

typedef enum {
    PrimFill,
    PrimRect1,
    PrimRect3,
    PrimRectFill,
    PrimRound,
    PrimRoundFill,
    PrimCircle,
    PrimCircleFill,
    PrimLine1,
    PrimLine4,
    PrimLineSteep,
    PrimInvert,
    PrimBitmap,
    PrimCount,
} Prim;

static const uint8_t k_bitmap[] = {
    // 7 x 5, stride 4: a gradient with the padding nibble set to 0x0 (must be ignored)
    0x10, 0x32, 0x54, 0x06, 0x87, 0xA9, 0xCB, 0x0D, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x0F,
    0x21, 0x43, 0x65, 0x07,
};

static void draw_prim(PosCanvas* c, Prim p, int x, int y, int w, int h) {
    switch (p) {
        case PrimFill: pos_canvas_fill_rect(c, x, y, w, h, 3); break;
        case PrimRect1: pos_canvas_rect(c, x, y, w, h, 1, 0); break;
        case PrimRect3: pos_canvas_rect(c, x, y, w, h, 3, 5); break;
        case PrimRectFill: pos_canvas_rect(c, x, y, w, h, 0, 7); break;
        case PrimRound: pos_canvas_round_rect(c, x, y, w, h, 6, 2, 0); break;
        case PrimRoundFill: pos_canvas_round_rect(c, x, y, w, h, 5, 0, 9); break;
        case PrimCircle: pos_canvas_circle(c, x + w / 2, y + h / 2, w / 2, 2, 0); break;
        case PrimCircleFill: pos_canvas_circle(c, x + w / 2, y + h / 2, h / 2, 0, 4); break;
        case PrimLine1: pos_canvas_line(c, x, y, x + w, y + h, 1, 0); break;
        case PrimLine4: pos_canvas_line(c, x + w, y, x, y + h, 4, 2); break;
        case PrimLineSteep: pos_canvas_line(c, x, y, x + 3, y + h, 3, 1); break;
        case PrimInvert: pos_canvas_invert_rect(c, x, y, w, h); break;
        case PrimBitmap: pos_canvas_bitmap_g4(c, x, y, 7, 5, k_bitmap); break;
        default: break;
    }
}

/// Paint a pattern so invert and blends have something to work on.
static void pattern(PosCanvas* c) {
    for (int y = 0; y < pos_canvas_height(c); y++) {
        for (int x = 0; x < pos_canvas_width(c); x++) pos_canvas_pixel(c, x, y, (uint8_t)((x + 3 * y) % 16));
    }
}

/// Small-canvas result equals the window of the large canvas.
static bool clip_matches(Prim p, int x, int y, int w, int h) {
    PosCanvas* small = pos_canvas_alloc(SW, SH);
    PosCanvas* big = pos_canvas_alloc(SW + 2 * OFF, SH + 2 * OFF);
    if (small == NULL || big == NULL) return false;
    pattern(small);
    for (int py = 0; py < SH + 2 * OFF; py++) {
        for (int px = 0; px < SW + 2 * OFF; px++) {
            pos_canvas_pixel(big, px, py, (uint8_t)(((px - OFF) + 3 * (py - OFF) + 1600) % 16));
        }
    }
    // The odd-width padding nibble of the small canvas must never change.
    const uint8_t* data = pos_canvas_data(small);
    const int stride = pos_canvas_stride(small);
    uint8_t pad_before[SH];
    for (int r = 0; r < SH; r++) pad_before[r] = (uint8_t)(data[r * stride + stride - 1] >> 4);

    draw_prim(small, p, x, y, w, h);
    draw_prim(big, p, x + OFF, y + OFF, w, h);
    bool ok = true;
    for (int py = 0; py < SH && ok; py++) {
        for (int px = 0; px < SW; px++) {
            if (pos_canvas_get_pixel(small, px, py) != pos_canvas_get_pixel(big, px + OFF, py + OFF)) {
                ok = false;
                break;
            }
        }
        if ((uint8_t)(data[py * stride + stride - 1] >> 4) != pad_before[py]) ok = false;
    }
    ok = ok && ui_guard_intact();
    pos_canvas_free(small);
    pos_canvas_free(big);
    return ok;
}

POS_TEST(alloc_and_raw_layout) {
    ui_guard_alloc_install();
    CHECK(pos_canvas_alloc(0, 10) == NULL);
    CHECK(pos_canvas_alloc(10, -1) == NULL);
    CHECK(pos_canvas_alloc(100000, 10) == NULL);
    PosCanvas* c = pos_canvas_alloc(7, 3);
    CHECK_REQ(c != NULL);
    CHECK_EQ(pos_canvas_width(c), 7);
    CHECK_EQ(pos_canvas_height(c), 3);
    CHECK_EQ(pos_canvas_stride(c), 4);
    const uint8_t* d = pos_canvas_data(c);
    for (int i = 0; i < 12; i++) CHECK_EQ(d[i], 0xFF);  // white
    pos_canvas_pixel(c, 0, 0, 1);
    pos_canvas_pixel(c, 1, 0, 2);
    pos_canvas_pixel(c, 6, 2, 9);
    CHECK_EQ(d[0], 0x21);  // even x in the low nibble
    CHECK_EQ(d[11], 0xF9);
    CHECK(ui_guard_live() == 1);
    pos_canvas_free(c);
    CHECK(ui_guard_live() == 0);
    CHECK(ui_guard_total() == 1);  // the canvas came from the installed allocator
    // NULL canvases are ignored everywhere.
    pos_canvas_clear(NULL, 0);
    pos_canvas_fill_rect(NULL, 0, 0, 5, 5, 0);
    CHECK_EQ(pos_canvas_width(NULL), 0);
    CHECK_EQ(pos_canvas_get_pixel(NULL, 0, 0), 15);
    ui_guard_alloc_remove();
}

POS_TEST(pixel_clip_and_clamp) {
    PosCanvas* c = pos_canvas_alloc(5, 4);
    CHECK_REQ(c != NULL);
    pos_canvas_pixel(c, -1, 0, 0);
    pos_canvas_pixel(c, 5, 0, 0);
    pos_canvas_pixel(c, 0, -1, 0);
    pos_canvas_pixel(c, 0, 4, 0);
    CHECK_EQ(ui_ink(c, 15).count, 0);
    pos_canvas_pixel(c, 2, 1, 200);  // clamped to 15
    CHECK_EQ(pos_canvas_get_pixel(c, 2, 1), 15);
    pos_canvas_pixel(c, 4, 3, 0);
    CHECK_EQ(pos_canvas_get_pixel(c, 4, 3), 0);
    CHECK_EQ(pos_canvas_get_pixel(c, 5, 3), 15);
    CHECK_EQ(pos_canvas_get_pixel(c, -3, 0), 15);
    pos_canvas_clear(c, 99);
    CHECK_EQ(pos_canvas_get_pixel(c, 0, 0), 15);
    pos_canvas_clear(c, 6);
    CHECK_EQ(pos_canvas_get_pixel(c, 3, 2), 6);
    pos_canvas_free(c);
}

POS_TEST(clip_every_edge) {
    ui_guard_alloc_install();
    // (x, y, w, h): inside, across each edge, across corners, larger than the canvas.
    static const int k_pos[][4] = {
        {4, 3, 12, 9},  {-6, 4, 14, 8},  {15, 2, 14, 10}, {5, -5, 12, 10}, {4, 12, 13, 11},
        {-7, -6, 15, 12}, {16, 10, 14, 12}, {-10, -10, 43, 37}, {0, 0, SW, SH}, {1, 1, 1, 1},
    };
    for (int p = 0; p < PrimCount; p++) {
        for (size_t i = 0; i < sizeof(k_pos) / sizeof(k_pos[0]); i++) {
            const bool ok = clip_matches((Prim)p, k_pos[i][0], k_pos[i][1], k_pos[i][2], k_pos[i][3]);
            if (!ok) {
                CHECK_EQ(p * 100 + (int)i, -1);  // which primitive / position
            }
        }
    }
    CHECK(ui_guard_live() == 0);
    ui_guard_alloc_remove();
}

POS_TEST(clip_fully_outside) {
    static const int k_out[][4] = {
        {-30, 2, 20, 8}, {SW + 6, 2, 20, 8}, {2, -30, 8, 20}, {2, SH + 6, 8, 20}, {-40, -40, 20, 20},
    };
    for (int p = 0; p < PrimCount; p++) {
        for (size_t i = 0; i < sizeof(k_out) / sizeof(k_out[0]); i++) {
            PosCanvas* c = pos_canvas_alloc(SW, SH);
            CHECK_REQ(c != NULL);
            draw_prim(c, (Prim)p, k_out[i][0], k_out[i][1], k_out[i][2], k_out[i][3]);
            if (ui_ink(c, 15).count != 0) CHECK_EQ(p * 100 + (int)i, -1);
            pos_canvas_free(c);
        }
    }
}

POS_TEST(negative_and_zero_sizes) {
    PosCanvas* c = pos_canvas_alloc(SW, SH);
    CHECK_REQ(c != NULL);
    pos_canvas_fill_rect(c, 10, 10, -5, 4, 0);
    pos_canvas_fill_rect(c, 10, 10, 4, -5, 0);
    pos_canvas_fill_rect(c, 10, 10, 0, 4, 0);
    pos_canvas_rect(c, 10, 10, -5, -5, 1, 0);
    pos_canvas_round_rect(c, 10, 10, -8, 6, 3, 1, 0);
    pos_canvas_round_rect(c, 10, 10, 8, 0, 3, 0, 0);
    pos_canvas_circle(c, 10, 10, -1, 0, 0);
    pos_canvas_invert_rect(c, 10, 10, -3, 3);
    pos_canvas_bitmap_g4(c, 2, 2, -7, 5, k_bitmap);
    pos_canvas_bitmap_g4(c, 2, 2, 7, 0, k_bitmap);
    pos_canvas_bitmap_g4(c, 2, 2, 7, 5, NULL);
    CHECK_EQ(ui_ink(c, 15).count, 0);
    pos_canvas_free(c);
}

POS_TEST(extreme_coordinates) {
    ui_guard_alloc_install();
    PosCanvas* c = pos_canvas_alloc(SW, SH);
    CHECK_REQ(c != NULL);
    pos_canvas_fill_rect(c, INT_MIN, INT_MIN, INT_MAX, INT_MAX, 0);
    pos_canvas_fill_rect(c, INT_MAX, INT_MAX, INT_MAX, INT_MAX, 0);
    pos_canvas_rect(c, INT_MIN, 0, INT_MAX, 10, 2, 0);
    pos_canvas_round_rect(c, -5, -5, INT_MAX, INT_MAX, INT_MAX, 3, 0);
    pos_canvas_circle(c, 10, 10, INT_MAX, 5, 0);
    pos_canvas_circle(c, INT_MIN, INT_MAX, INT_MAX, 0, 0);
    pos_canvas_line(c, INT_MIN, INT_MIN, INT_MAX, INT_MAX, INT_MAX, 0);
    pos_canvas_line(c, INT_MIN, 5, INT_MAX, 5, 1, 0);
    pos_canvas_invert_rect(c, INT_MIN, INT_MIN, INT_MAX, INT_MAX);
    pos_canvas_bitmap_g4(c, INT_MAX - 3, 0, 7, 5, k_bitmap);
    CHECK(ui_guard_intact());
    pos_canvas_free(c);
    ui_guard_alloc_remove();
}

POS_TEST(invert_rect_values) {
    PosCanvas* c = pos_canvas_alloc(SW, SH);
    PosCanvas* ref = pos_canvas_alloc(SW, SH);
    CHECK_REQ(c != NULL && ref != NULL);
    pattern(c);
    pattern(ref);
    pos_canvas_invert_rect(c, 3, 2, 8, 5);  // odd start x, odd end x
    for (int y = 0; y < SH; y++) {
        for (int x = 0; x < SW; x++) {
            const bool in = x >= 3 && x < 11 && y >= 2 && y < 7;
            const int want = in ? 15 - pos_canvas_get_pixel(ref, x, y) : pos_canvas_get_pixel(ref, x, y);
            if (pos_canvas_get_pixel(c, x, y) != want) CHECK_EQ(x * 100 + y, -1);
        }
    }
    pos_canvas_invert_rect(c, 3, 2, 8, 5);
    CHECK(ui_bytes_equal(c, ref));
    pos_canvas_invert_rect(c, 4, 0, 1, SH);  // single even column
    CHECK_EQ(pos_canvas_get_pixel(c, 4, 0), 15 - pos_canvas_get_pixel(ref, 4, 0));
    CHECK_EQ(pos_canvas_get_pixel(c, 5, 0), pos_canvas_get_pixel(ref, 5, 0));
    pos_canvas_free(c);
    pos_canvas_free(ref);
}

POS_TEST(bitmap_odd_width) {
    for (int x0 = 0; x0 < 2; x0++) {  // even and odd destination x
        PosCanvas* c = pos_canvas_alloc(SW, SH);
        CHECK_REQ(c != NULL);
        pos_canvas_bitmap_g4(c, 3 + x0, 4, 7, 5, k_bitmap);
        for (int sy = 0; sy < 5; sy++) {
            for (int sx = 0; sx < 7; sx++) {
                const uint8_t b = k_bitmap[sy * 4 + sx / 2];
                const int want = (sx & 1) ? (b >> 4) : (b & 0x0F);
                if (pos_canvas_get_pixel(c, 3 + x0 + sx, 4 + sy) != want) CHECK_EQ(sy * 10 + sx, -1);
            }
            // The padding nibble (0) must not be drawn: the pixel after the row stays white.
            CHECK_EQ(pos_canvas_get_pixel(c, 3 + x0 + 7, 4 + sy), 15);
        }
        CHECK_EQ(ui_ink(c, 15).count, 4 * 7);  // row 3 is all white (0xF)
        pos_canvas_free(c);
    }
}

POS_TEST(rect_outline_shape) {
    PosCanvas* c = pos_canvas_alloc(SW, SH);
    CHECK_REQ(c != NULL);
    pos_canvas_rect(c, 2, 3, 10, 8, 2, 0);
    const InkBox b = ui_ink(c, 15);
    CHECK_EQ(b.x0, 2);
    CHECK_EQ(b.y0, 3);
    CHECK_EQ(b.x1, 12);
    CHECK_EQ(b.y1, 11);
    CHECK_EQ(b.count, 10 * 8 - 6 * 4);
    CHECK_EQ(pos_canvas_get_pixel(c, 6, 6), 15);
    pos_canvas_free(c);
}

POS_TEST(round_rect_shape) {
    PosCanvas* a = pos_canvas_alloc(40, 30);
    PosCanvas* b = pos_canvas_alloc(40, 30);
    CHECK_REQ(a != NULL && b != NULL);
    // Radius 0 is a plain rectangle.
    pos_canvas_round_rect(a, 3, 4, 20, 12, 0, 0, 0);
    pos_canvas_fill_rect(b, 3, 4, 20, 12, 0);
    CHECK(ui_bytes_equal(a, b));
    pos_canvas_clear(a, 15);
    pos_canvas_clear(b, 15);
    pos_canvas_round_rect(a, 3, 4, 20, 12, 0, 2, 0);
    pos_canvas_rect(b, 3, 4, 20, 12, 2, 0);
    CHECK(ui_bytes_equal(a, b));
    // A huge radius is clamped to min(w, h) / 2.
    pos_canvas_clear(a, 15);
    pos_canvas_clear(b, 15);
    pos_canvas_round_rect(a, 3, 4, 30, 20, 1000, 3, 0);
    pos_canvas_round_rect(b, 3, 4, 30, 20, 10, 3, 0);
    CHECK(ui_bytes_equal(a, b));
    // Corners are cut, edge midpoints are drawn, shape is symmetric, inside is empty.
    pos_canvas_clear(a, 15);
    pos_canvas_round_rect(a, 2, 2, 30, 20, 8, 2, 0);
    CHECK_EQ(pos_canvas_get_pixel(a, 2, 2), 15);
    CHECK_EQ(pos_canvas_get_pixel(a, 31, 21), 15);
    CHECK_EQ(pos_canvas_get_pixel(a, 17, 2), 0);
    CHECK_EQ(pos_canvas_get_pixel(a, 2, 12), 0);
    CHECK_EQ(pos_canvas_get_pixel(a, 17, 12), 15);
    bool sym = true;
    for (int y = 0; y < 20; y++) {
        for (int x = 0; x < 30; x++) {
            const uint8_t v = pos_canvas_get_pixel(a, 2 + x, 2 + y);
            if (v != pos_canvas_get_pixel(a, 2 + 29 - x, 2 + y) || v != pos_canvas_get_pixel(a, 2 + x, 2 + 19 - y)) {
                sym = false;
            }
        }
    }
    CHECK(sym);
    const InkBox ib = ui_ink(a, 15);
    CHECK_EQ(ib.x0, 2);
    CHECK_EQ(ib.x1, 32);
    CHECK_EQ(ib.y0, 2);
    CHECK_EQ(ib.y1, 22);
    pos_canvas_free(a);
    pos_canvas_free(b);
}

POS_TEST(circle_shape) {
    PosCanvas* c = pos_canvas_alloc(41, 41);
    CHECK_REQ(c != NULL);
    pos_canvas_circle(c, 20, 20, 0, 0, 0);
    CHECK_EQ(ui_ink(c, 15).count, 1);
    pos_canvas_clear(c, 15);
    pos_canvas_circle(c, 20, 20, 15, 0, 0);
    InkBox b = ui_ink(c, 15);
    CHECK_EQ(b.x0, 5);
    CHECK_EQ(b.x1, 36);
    CHECK_EQ(b.y0, 5);
    CHECK_EQ(b.y1, 36);
    const int filled = b.count;
    CHECK(filled > 700 && filled < 800);  // d^2 <= r^2 + r: about pi * 15.5^2 = 755
    pos_canvas_clear(c, 15);
    pos_canvas_circle(c, 20, 20, 15, 3, 0);
    b = ui_ink(c, 15);
    CHECK_EQ(b.x0, 5);
    CHECK_EQ(b.x1, 36);
    CHECK_EQ(pos_canvas_get_pixel(c, 20, 20), 15);
    CHECK_EQ(pos_canvas_get_pixel(c, 20, 5), 0);
    CHECK_EQ(pos_canvas_get_pixel(c, 20, 7), 0);
    CHECK_EQ(pos_canvas_get_pixel(c, 20, 8), 15);
    CHECK(b.count < filled);
    pos_canvas_free(c);
}

POS_TEST(line_shape) {
    PosCanvas* c = pos_canvas_alloc(40, 30);
    CHECK_REQ(c != NULL);
    pos_canvas_line(c, 2, 3, 8, 3, 1, 0);  // endpoints included
    InkBox b = ui_ink(c, 15);
    CHECK_EQ(b.count, 7);
    CHECK_EQ(b.x0, 2);
    CHECK_EQ(b.x1, 9);
    pos_canvas_clear(c, 15);
    pos_canvas_line(c, 10, 2, 10, 20, 3, 0);  // square caps: 3 wide, 1 px past each end
    b = ui_ink(c, 15);
    CHECK_EQ(b.x0, 9);
    CHECK_EQ(b.x1, 12);
    CHECK_EQ(b.y0, 1);
    CHECK_EQ(b.y1, 22);
    pos_canvas_clear(c, 15);
    pos_canvas_line(c, 5, 5, 5, 5, 0, 0);  // thickness < 1 is 1: one dot
    CHECK_EQ(ui_ink(c, 15).count, 1);
    pos_canvas_clear(c, 15);
    pos_canvas_line(c, 4, 4, 4, 4, 4, 0);  // a 4 x 4 square
    CHECK_EQ(ui_ink(c, 15).count, 16);
    // Thin lines in every direction are connected: each row between the ends has ink,
    // and consecutive rows touch.
    static const int k_ends[][4] = {{1, 1, 38, 28}, {38, 1, 1, 28}, {3, 2, 9, 27}, {30, 28, 2, 20}, {0, 15, 39, 16}};
    for (size_t i = 0; i < sizeof(k_ends) / sizeof(k_ends[0]); i++) {
        pos_canvas_clear(c, 15);
        pos_canvas_line(c, k_ends[i][0], k_ends[i][1], k_ends[i][2], k_ends[i][3], 1, 0);
        const int ya = k_ends[i][1] < k_ends[i][3] ? k_ends[i][1] : k_ends[i][3];
        const int yb = k_ends[i][1] < k_ends[i][3] ? k_ends[i][3] : k_ends[i][1];
        int prev_lo = -1;
        int prev_hi = -1;
        bool ok = true;
        for (int y = ya; y <= yb; y++) {
            int lo = -1;
            int hi = -1;
            for (int x = 0; x < 40; x++) {
                if (pos_canvas_get_pixel(c, x, y) == 0) {
                    if (lo < 0) lo = x;
                    hi = x;
                }
            }
            if (lo < 0) ok = false;
            if (prev_lo >= 0 && lo >= 0 && (lo > prev_hi + 1 || hi < prev_lo - 1)) ok = false;
            prev_lo = lo;
            prev_hi = hi;
        }
        CHECK(ok);
        CHECK_EQ(pos_canvas_get_pixel(c, k_ends[i][0], k_ends[i][1]), 0);
        CHECK_EQ(pos_canvas_get_pixel(c, k_ends[i][2], k_ends[i][3]), 0);
    }
    pos_canvas_free(c);
}

POS_TEST(copy_paste_rect) {
    ui_guard_alloc_install();
    PosCanvas* c = pos_canvas_alloc(SW, SH);
    PosCanvas* ref = pos_canvas_alloc(SW, SH);
    CHECK_REQ(c != NULL && ref != NULL);
    CHECK_EQ(pos_canvas_rect_bytes(7, 3), 12);
    CHECK_EQ(pos_canvas_rect_bytes(0, 3), 0);
    CHECK_EQ(pos_canvas_rect_bytes(4, -1), 0);
    // Even and odd x, inside and across every edge: copy, scribble, paste = original.
    static const int k_r[][4] = {{2, 3, 9, 6}, {3, 2, 8, 7}, {5, 4, 1, 1}, {-3, -2, 9, 8}, {16, 10, 12, 12}, {-5, 5, 40, 3}};
    for (size_t i = 0; i < sizeof(k_r) / sizeof(k_r[0]); i++) {
        pattern(c);
        pattern(ref);
        const PosRect r = {(int16_t)k_r[i][0], (int16_t)k_r[i][1], (int16_t)k_r[i][2], (int16_t)k_r[i][3]};
        uint8_t buf[256];
        const size_t n = pos_canvas_rect_bytes(r.w, r.h);
        CHECK_REQ(n <= sizeof(buf));
        pos_canvas_copy_rect(c, r, buf);
        // The saved bytes are the pixels (white outside the canvas).
        bool same = true;
        const int stride = (r.w + 1) / 2;
        for (int y = 0; y < r.h; y++) {
            for (int x = 0; x < r.w; x++) {
                const uint8_t b = buf[y * stride + x / 2];
                const int v = (x & 1) ? (b >> 4) : (b & 0x0F);
                if (v != pos_canvas_get_pixel(ref, r.x + x, r.y + y)) same = false;
            }
        }
        CHECK(same);
        pos_canvas_fill_rect(c, r.x, r.y, r.w, r.h, 0);
        pos_canvas_paste_rect(c, r, buf);
        if (!ui_bytes_equal(c, ref)) CHECK_EQ((int)i, -1);
    }
    pos_canvas_copy_rect(NULL, (PosRect){0, 0, 4, 4}, NULL);
    pos_canvas_paste_rect(NULL, (PosRect){0, 0, 4, 4}, NULL);
    CHECK(ui_guard_intact());
    pos_canvas_free(c);
    pos_canvas_free(ref);
    ui_guard_alloc_remove();
}

static const PosTestCase k_cases[] = {
    POS_CASE(copy_paste_rect),
    POS_CASE(alloc_and_raw_layout), POS_CASE(pixel_clip_and_clamp), POS_CASE(clip_every_edge),
    POS_CASE(clip_fully_outside),   POS_CASE(negative_and_zero_sizes), POS_CASE(extreme_coordinates),
    POS_CASE(invert_rect_values),   POS_CASE(bitmap_odd_width),     POS_CASE(rect_outline_shape),
    POS_CASE(round_rect_shape),     POS_CASE(circle_shape),         POS_CASE(line_shape),
};
const PosTestSuite pos_ui_suite_canvas = POS_SUITE("canvas", k_cases);
