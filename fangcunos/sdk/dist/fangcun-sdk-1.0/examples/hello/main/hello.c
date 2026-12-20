/*
 * hello: the smallest useful FangCunOS app (sdk/README.md).
 *
 *   right key          +1 with a short beep (API 0.3); only the number is refreshed (Fast)
 *   right key, long    asks "归零？" in a system dialog (API 0.3); OK sets zero
 *   touch              shows the coordinates where the finger went down
 *   left key (Back)    hello has one level only, so Back closes it (API 0.2)
 *   middle key         the system closes the app (FcEventExit)
 *
 * The count is kept in count.txt in the app's data directory (files, API 0.4):
 * read once at start, written back when the app is closed and only if it changed.
 * If the card cannot be read or written the app runs on and shows "未保存".
 */
#include <stdio.h>

#include "fc_api.h"

#define W 684
#define TITLE_Y 80
#define HINT_Y 180
#define NUM_BOX ((FcRect){ 42, 360, 600, 300 })
#define TOUCH_BOX ((FcRect){ 42, 760, 600, 80 })
#define SAVE_BOX ((FcRect){ 42, 680, 600, 50 })
#define COUNT_FILE "count.txt"

/// Read the count from COUNT_FILE. No file yet: *n = 0 and true. Anything else that goes
/// wrong (no card, read error, not a number): *n = 0 and false.
static bool load_count(int* n) {
    *n = 0;
    const int f = fc_file_open(COUNT_FILE, FC_FILE_READ);
    if (f == FcFileErrNotFound) return true;
    if (f < 0) {
        fc_app_log("open %s: %d", COUNT_FILE, f);
        return false;
    }
    char text[16];
    const int got = fc_file_read(f, text, sizeof(text) - 1);
    fc_file_close(f);
    if (got <= 0) {
        fc_app_log("read %s: %d", COUNT_FILE, got);
        return false;
    }
    int v = 0;
    int i = 0;
    for (; i < got && text[i] >= '0' && text[i] <= '9' && i < 9; i++) v = v * 10 + (text[i] - '0');
    if (i == 0 || (i < got && text[i] != '\n')) {
        fc_app_log("%s is not a number", COUNT_FILE);
        return false;
    }
    *n = v;
    return true;
}

/// Write the count to COUNT_FILE and sync it to the card. Returns false on any error.
static bool save_count(int n) {
    const int f = fc_file_open(COUNT_FILE, FC_FILE_WRITE | FC_FILE_CREATE | FC_FILE_TRUNC);
    if (f < 0) {
        fc_app_log("open %s for writing: %d", COUNT_FILE, f);
        return false;
    }
    char text[16];
    const int len = snprintf(text, sizeof(text), "%d\n", n);
    int err = fc_file_write(f, text, (uint32_t)len);
    if (err == len) err = fc_file_sync(f);
    const int closed = fc_file_close(f);
    if (err < 0 || closed < 0 || (err > 0 && err != len)) {
        fc_app_log("write %s: %d / %d", COUNT_FILE, err, closed);
        return false;
    }
    return true;
}

static void draw_number(FcCanvas* c, int n) {
    const FcRect box = NUM_BOX;
    fc_canvas_fill_rect(c, box.x, box.y, box.w, box.h, FC_GRAY_WHITE);
    char text[16];
    snprintf(text, sizeof(text), "%d", n);
    fc_text_draw_box(c, box, 200, FcFontBold, FC_GRAY_BLACK, FcAlignCenter, text);
}

static void draw_touch(FcCanvas* c, int x, int y) {
    const FcRect box = TOUCH_BOX;
    fc_canvas_fill_rect(c, box.x, box.y, box.w, box.h, FC_GRAY_WHITE);
    char text[48];
    if (x < 0) {
        snprintf(text, sizeof(text), "点一下屏幕");
    } else {
        snprintf(text, sizeof(text), "触摸 (%d, %d)", x, y);
    }
    fc_text_draw_box(c, box, 40, FcFontRegular, FC_GRAY_BLACK, FcAlignCenter, text);
}

static void draw_saved(FcCanvas* c, bool saved) {
    const FcRect box = SAVE_BOX;
    fc_canvas_fill_rect(c, box.x, box.y, box.w, box.h, FC_GRAY_WHITE);
    if (!saved) fc_text_draw_box(c, box, 28, FcFontRegular, FC_GRAY_BLACK, FcAlignCenter, "未保存");
}

static void draw_page(FcCanvas* c, int n, bool saved) {
    fc_canvas_clear(c, FC_GRAY_WHITE);
    fc_text_draw_box(c, (FcRect){ 0, TITLE_Y, W, 80 }, 64, FcFontBold, FC_GRAY_BLACK, FcAlignCenter,
                      "你好，小纸 Pico");
    fc_text_draw_box(c, (FcRect){ 24, HINT_Y, W - 48, 50 }, 28, FcFontRegular, 5, FcAlignCenter,
                      "右键加一 · 右键长按归零 · 点屏幕看坐标");
    fc_canvas_line(c, 42, 300, W - 42, 300, 3, FC_GRAY_BLACK);
    draw_number(c, n);
    draw_saved(c, saved);
    draw_touch(c, -1, -1);
    fc_text_draw_box(c, (FcRect){ 0, 1120, W, 50 }, 26, FcFontRegular, 6, FcAlignCenter, "左键返回：退出");
}

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    FcCanvas* c = fc_app_canvas();
    int n = 0;
    const bool loaded = load_count(&n);
    const int start = n;
    draw_page(c, n, loaded);
    fc_app_update(FcRefreshFull, NULL);
    fc_app_log("started, n=%d%s", n, loaded ? "" : " (not loaded)");

    FcEvent ev;
    while (fc_app_next_event(&ev, FC_APP_FOREVER)) {
        // Back at the top level (hello has only one) means: leave the app.
        if (ev.type == FcEventExit || ev.type == FcEventBack) break;
        if (ev.type == FcEventKeyShort && ev.key == FcKeyRight) {
            n++;
            fc_app_beep(1760, 40);  // returns at once; silent if sound is off in the settings
            draw_number(c, n);
            const FcRect area = NUM_BOX;
            fc_app_update(FcRefreshFast, &area);
        } else if (ev.type == FcEventKeyLong && ev.key == FcKeyRight) {
            // The dialog saves and restores the screen itself; it returns Cancel
            // (and exit is requested) if the system closes the app meanwhile.
            const int answer = fc_app_dialog("归零？", NULL, "确定", "取消");
            if (fc_app_exit_requested()) break;
            if (answer == FcDialogOk && n != 0) {
                n = 0;
                draw_number(c, n);
                const FcRect area = NUM_BOX;
                fc_app_update(FcRefreshFast, &area);
            }
        } else if (ev.type == FcEventTouchDown) {
            draw_touch(c, ev.x, ev.y);
            const FcRect area = TOUCH_BOX;
            fc_app_update(FcRefreshFast, &area);
        }
    }
    // Write back only when the count changed (not on every key press).
    if (n != start && !save_count(n)) {
        // The app is closing; show it anyway for the moment it is still on screen.
        draw_saved(c, false);
        const FcRect area = SAVE_BOX;
        fc_app_update(FcRefreshFast, &area);
    }
    fc_app_log("bye, n=%d", n);
    return 0;
}
