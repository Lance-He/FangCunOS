/*
 * Boot screen: drawn once with a Full refresh, then each finished stage grows
 * a rounded progress bar with a Fast refresh of the bar area only.
 */
#include <stdio.h>

#include "desktop.h"
#include "desktop_internal.h"

static void fill_progress(PosCanvas* c, int stage) {
    const DlRect r = dl_boot_bar_fill(stage);
    if (r.w > 0) {
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, DL_BOOT_BAR_FILL_RADIUS, 0, POS_GRAY_BLACK);
    }
}

void boot_screen_begin(void) {
    PosCanvas* c = pos_gui_desktop_canvas();
    if (c == NULL) return;
    pos_canvas_clear(c, POS_GRAY_WHITE);

    pos_text_draw_box(c, desktop_rect((DlRect){ 0, DL_BOOT_TITLE_Y, DL_SCREEN_W, DL_BOOT_TITLE_SIZE }),
                      DL_BOOT_TITLE_SIZE, PosFontBold, POS_GRAY_BLACK, PosAlignCenter, "PicoOS");
    pos_canvas_fill_rect(c, (DL_SCREEN_W - DL_BOOT_RULE_W) / 2, DL_BOOT_RULE_Y, DL_BOOT_RULE_W, DL_BOOT_RULE_H,
                         POS_GRAY_BLACK);
    pos_text_draw_box(c, desktop_rect((DlRect){ 0, DL_BOOT_SUB_Y, DL_SCREEN_W, DL_BOOT_SUB_SIZE }),
                      DL_BOOT_SUB_SIZE, PosFontRegular, DL_BOOT_SUB_GRAY, PosAlignCenter, "小纸 Pico");

    const DlRect bar = DL_BOOT_BAR_RECT;
    pos_canvas_round_rect(c, bar.x, bar.y, bar.w, bar.h, DL_BOOT_BAR_RADIUS, DL_BOOT_BAR_LINE, POS_GRAY_BLACK);
    fill_progress(c, BootStageDisplay);

    char ver[32];
    snprintf(ver, sizeof ver, "PicoOS %s", pos_sys_os_version());
    pos_text_draw_box(c, desktop_rect((DlRect){ 0, DL_BOOT_VER_Y, DL_SCREEN_W, DL_BOOT_VER_SIZE }),
                      DL_BOOT_VER_SIZE, PosFontRegular, DL_BOOT_VER_GRAY, PosAlignCenter, ver);

    desktop_present(PosRefreshFull, NULL);
}

void boot_screen_step(BootStage stage) {
    PosCanvas* c = pos_gui_desktop_canvas();
    if (c == NULL || stage < BootStageDisplay || stage > BootStageDesktop) return;
    fill_progress(c, (int)stage);
    const DlRect area = DL_BOOT_BAR_AREA;
    desktop_present(PosRefreshFast, &area);
}
