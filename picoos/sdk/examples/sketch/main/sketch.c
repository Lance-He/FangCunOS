/*
 * sketch: draw with a finger (sdk/README.md).
 *
 *   finger       draws a line; only the small rectangle around new segments is
 *                refreshed (Fast), several queued moves are drawn per refresh
 *   right key        asks in a system dialog (API 0.3), then clears (Full)
 *   right key, long  pen width 4 / 10
 *   left key (Back)  one level only, so Back closes the app (API 0.2)
 *   middle key       the system closes the app (PosEventExit)
 */
#include <stdio.h>

#include "pos_api.h"

#define W 684
#define H 1216
#define HINT_H 64

typedef struct {
    int x0, y0, x1, y1;
    bool any;
} Dirty;

static void dirty_add(Dirty* d, int x0, int y0, int x1, int y1, int pad) {
    const int lx = (x0 < x1 ? x0 : x1) - pad, hx = (x0 > x1 ? x0 : x1) + pad;
    const int ly = (y0 < y1 ? y0 : y1) - pad, hy = (y0 > y1 ? y0 : y1) + pad;
    if (!d->any) {
        *d = (Dirty){ lx, ly, hx, hy, true };
        return;
    }
    if (lx < d->x0) d->x0 = lx;
    if (ly < d->y0) d->y0 = ly;
    if (hx > d->x1) d->x1 = hx;
    if (hy > d->y1) d->y1 = hy;
}

static void draw_hint(PosCanvas* c, int pen) {
    pos_canvas_fill_rect(c, 0, 0, W, HINT_H, POS_GRAY_WHITE);
    char text[96];
    snprintf(text, sizeof(text), "画板 · 右键清空 · 长按右键笔粗 %d · 左键退出", pen);
    pos_text_draw_box(c, (PosRect){ 16, 0, W - 32, HINT_H - 4 }, 30, PosFontRegular, POS_GRAY_BLACK,
                      PosAlignCenter, text);
    pos_canvas_fill_rect(c, 0, HINT_H - 3, W, 3, POS_GRAY_BLACK);
}

static void clear_page(PosCanvas* c, int pen) {
    pos_canvas_clear(c, POS_GRAY_WHITE);
    draw_hint(c, pen);
}

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    PosCanvas* c = pos_app_canvas();
    int pen = 4;
    int lx = -1, ly = -1;
    clear_page(c, pen);
    pos_app_update(PosRefreshFull, NULL);

    PosEvent ev;
    bool running = true;
    while (running && pos_app_next_event(&ev, POS_APP_FOREVER)) {
        Dirty dirty = { 0 };
        // Handle this event and everything already queued, then refresh once.
        do {
            switch (ev.type) {
                case PosEventExit:
                case PosEventBack:  // top level: Back leaves the app
                    running = false;
                    break;
                case PosEventTouchDown:
                    lx = ev.x;
                    ly = ev.y < HINT_H ? HINT_H : ev.y;
                    pos_canvas_circle(c, lx, ly, pen / 2, 0, POS_GRAY_BLACK);
                    dirty_add(&dirty, lx, ly, lx, ly, pen);
                    break;
                case PosEventTouchMove:
                case PosEventTouchUp:
                    if (lx >= 0) {
                        const int y = ev.y < HINT_H ? HINT_H : ev.y;
                        pos_canvas_line(c, lx, ly, ev.x, y, pen, POS_GRAY_BLACK);
                        dirty_add(&dirty, lx, ly, ev.x, y, pen);
                        lx = ev.x;
                        ly = y;
                    }
                    if (ev.type == PosEventTouchUp) lx = ly = -1;
                    break;
                case PosEventKeyShort:
                    if (ev.key == PosKeyRight) {
                        // The dialog refreshes the whole screen (Page) on open and
                        // close, which also shows any stroke not refreshed yet.
                        const int answer = pos_app_dialog("清空画板？", "画好的内容会全部擦掉。", "清空", "取消");
                        dirty.any = false;
                        lx = ly = -1;
                        if (pos_app_exit_requested()) {
                            running = false;
                        } else if (answer == PosDialogOk) {
                            clear_page(c, pen);
                            pos_app_update(PosRefreshFull, NULL);
                        }
                    }
                    break;
                case PosEventKeyLong:
                    if (ev.key == PosKeyRight) {
                        pen = pen == 4 ? 10 : 4;
                        draw_hint(c, pen);
                        dirty_add(&dirty, 0, 0, W - 1, HINT_H - 1, 0);
                    }
                    break;
                default:
                    break;
            }
        } while (running && pos_app_next_event(&ev, 0));
        if (running && dirty.any) {
            const PosRect area = { (int16_t)dirty.x0, (int16_t)dirty.y0, (int16_t)(dirty.x1 - dirty.x0 + 1),
                                   (int16_t)(dirty.y1 - dirty.y0 + 1) };
            pos_app_update(PosRefreshFast, &area);
        }
    }
    return 0;
}
