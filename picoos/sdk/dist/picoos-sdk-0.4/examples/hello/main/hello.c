/*
 * hello: the smallest useful PicoOS app (sdk/README.md).
 *
 *   right key          +1 with a short beep (API 0.3); only the number is refreshed (Fast)
 *   right key, long    asks "归零？" in a system dialog (API 0.3); OK sets zero
 *   touch              shows the coordinates where the finger went down
 *   left key (Back)    hello has one level only, so Back closes it (API 0.2)
 *   middle key         the system closes the app (PosEventExit)
 *
 * The count is kept in count.txt in the app's data directory (files, API 0.4):
 * read once at start, written back when the app is closed and only if it changed.
 * If the card cannot be read or written the app runs on and shows "未保存".
 */
#include <stdio.h>

#include "pos_api.h"

#define W 684
#define TITLE_Y 80
#define HINT_Y 180
#define NUM_BOX ((PosRect){ 42, 360, 600, 300 })
#define TOUCH_BOX ((PosRect){ 42, 760, 600, 80 })
#define SAVE_BOX ((PosRect){ 42, 680, 600, 50 })
#define COUNT_FILE "count.txt"

/// Read the count from COUNT_FILE. No file yet: *n = 0 and true. Anything else that goes
/// wrong (no card, read error, not a number): *n = 0 and false.
static bool load_count(int* n) {
    *n = 0;
    const int f = pos_file_open(COUNT_FILE, POS_FILE_READ);
    if (f == PosFileErrNotFound) return true;
    if (f < 0) {
        pos_app_log("open %s: %d", COUNT_FILE, f);
        return false;
    }
    char text[16];
    const int got = pos_file_read(f, text, sizeof(text) - 1);
    pos_file_close(f);
    if (got <= 0) {
        pos_app_log("read %s: %d", COUNT_FILE, got);
        return false;
    }
    int v = 0;
    int i = 0;
    for (; i < got && text[i] >= '0' && text[i] <= '9' && i < 9; i++) v = v * 10 + (text[i] - '0');
    if (i == 0 || (i < got && text[i] != '\n')) {
        pos_app_log("%s is not a number", COUNT_FILE);
        return false;
    }
    *n = v;
    return true;
}

/// Write the count to COUNT_FILE and sync it to the card. Returns false on any error.
static bool save_count(int n) {
    const int f = pos_file_open(COUNT_FILE, POS_FILE_WRITE | POS_FILE_CREATE | POS_FILE_TRUNC);
    if (f < 0) {
        pos_app_log("open %s for writing: %d", COUNT_FILE, f);
        return false;
    }
    char text[16];
    const int len = snprintf(text, sizeof(text), "%d\n", n);
    int err = pos_file_write(f, text, (uint32_t)len);
    if (err == len) err = pos_file_sync(f);
    const int closed = pos_file_close(f);
    if (err < 0 || closed < 0 || (err > 0 && err != len)) {
        pos_app_log("write %s: %d / %d", COUNT_FILE, err, closed);
        return false;
    }
    return true;
}

static void draw_number(PosCanvas* c, int n) {
    const PosRect box = NUM_BOX;
    pos_canvas_fill_rect(c, box.x, box.y, box.w, box.h, POS_GRAY_WHITE);
    char text[16];
    snprintf(text, sizeof(text), "%d", n);
    pos_text_draw_box(c, box, 200, PosFontBold, POS_GRAY_BLACK, PosAlignCenter, text);
}

static void draw_touch(PosCanvas* c, int x, int y) {
    const PosRect box = TOUCH_BOX;
    pos_canvas_fill_rect(c, box.x, box.y, box.w, box.h, POS_GRAY_WHITE);
    char text[48];
    if (x < 0) {
        snprintf(text, sizeof(text), "点一下屏幕");
    } else {
        snprintf(text, sizeof(text), "触摸 (%d, %d)", x, y);
    }
    pos_text_draw_box(c, box, 40, PosFontRegular, POS_GRAY_BLACK, PosAlignCenter, text);
}

static void draw_saved(PosCanvas* c, bool saved) {
    const PosRect box = SAVE_BOX;
    pos_canvas_fill_rect(c, box.x, box.y, box.w, box.h, POS_GRAY_WHITE);
    if (!saved) pos_text_draw_box(c, box, 28, PosFontRegular, POS_GRAY_BLACK, PosAlignCenter, "未保存");
}

static void draw_page(PosCanvas* c, int n, bool saved) {
    pos_canvas_clear(c, POS_GRAY_WHITE);
    pos_text_draw_box(c, (PosRect){ 0, TITLE_Y, W, 80 }, 64, PosFontBold, POS_GRAY_BLACK, PosAlignCenter,
                      "你好，小纸 Pico");
    pos_text_draw_box(c, (PosRect){ 24, HINT_Y, W - 48, 50 }, 28, PosFontRegular, 5, PosAlignCenter,
                      "右键加一 · 右键长按归零 · 点屏幕看坐标");
    pos_canvas_line(c, 42, 300, W - 42, 300, 3, POS_GRAY_BLACK);
    draw_number(c, n);
    draw_saved(c, saved);
    draw_touch(c, -1, -1);
    pos_text_draw_box(c, (PosRect){ 0, 1120, W, 50 }, 26, PosFontRegular, 6, PosAlignCenter, "左键返回：退出");
}

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    PosCanvas* c = pos_app_canvas();
    int n = 0;
    const bool loaded = load_count(&n);
    const int start = n;
    draw_page(c, n, loaded);
    pos_app_update(PosRefreshFull, NULL);
    pos_app_log("started, n=%d%s", n, loaded ? "" : " (not loaded)");

    PosEvent ev;
    while (pos_app_next_event(&ev, POS_APP_FOREVER)) {
        // Back at the top level (hello has only one) means: leave the app.
        if (ev.type == PosEventExit || ev.type == PosEventBack) break;
        if (ev.type == PosEventKeyShort && ev.key == PosKeyRight) {
            n++;
            pos_app_beep(1760, 40);  // returns at once; silent if sound is off in the settings
            draw_number(c, n);
            const PosRect area = NUM_BOX;
            pos_app_update(PosRefreshFast, &area);
        } else if (ev.type == PosEventKeyLong && ev.key == PosKeyRight) {
            // The dialog saves and restores the screen itself; it returns Cancel
            // (and exit is requested) if the system closes the app meanwhile.
            const int answer = pos_app_dialog("归零？", NULL, "确定", "取消");
            if (pos_app_exit_requested()) break;
            if (answer == PosDialogOk && n != 0) {
                n = 0;
                draw_number(c, n);
                const PosRect area = NUM_BOX;
                pos_app_update(PosRefreshFast, &area);
            }
        } else if (ev.type == PosEventTouchDown) {
            draw_touch(c, ev.x, ev.y);
            const PosRect area = TOUCH_BOX;
            pos_app_update(PosRefreshFast, &area);
        }
    }
    // Write back only when the count changed (not on every key press).
    if (n != start && !save_count(n)) {
        // The app is closing; show it anyway for the moment it is still on screen.
        draw_saved(c, false);
        const PosRect area = SAVE_BOX;
        pos_app_update(PosRefreshFast, &area);
    }
    pos_app_log("bye, n=%d", n);
    return 0;
}
