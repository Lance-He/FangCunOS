/*
 * Boot screen: drawn once with a Full refresh, then each finished stage grows
 * a rounded progress bar with a Fast refresh of the bar area only.
 */
#include <stdio.h>

#include "desktop.h"
#include "desktop_internal.h"

static void fill_progress(FcCanvas* c, int stage) {
    const DlRect r = dl_boot_bar_fill(stage);
    if (r.w > 0) {
        fc_canvas_round_rect(c, r.x, r.y, r.w, r.h, DL_BOOT_BAR_FILL_RADIUS, 0, FC_GRAY_BLACK);
    }
}

void boot_screen_begin(void) {
    FcCanvas* c = fc_gui_desktop_canvas();
    if (c == NULL) return;
    fc_canvas_clear(c, FC_GRAY_WHITE);

    fc_text_draw_box(c, desktop_rect((DlRect){ 0, DL_BOOT_TITLE_Y, DL_SCREEN_W, DL_BOOT_TITLE_SIZE }),
                      DL_BOOT_TITLE_SIZE, FcFontBold, FC_GRAY_BLACK, FcAlignCenter, "FangCunOS");
    fc_canvas_fill_rect(c, (DL_SCREEN_W - DL_BOOT_RULE_W) / 2, DL_BOOT_RULE_Y, DL_BOOT_RULE_W, DL_BOOT_RULE_H,
                         FC_GRAY_BLACK);
    fc_text_draw_box(c, desktop_rect((DlRect){ 0, DL_BOOT_SUB_Y, DL_SCREEN_W, DL_BOOT_SUB_SIZE }),
                      DL_BOOT_SUB_SIZE, FcFontRegular, DL_BOOT_SUB_GRAY, FcAlignCenter, "小纸 Pico");

    const DlRect bar = DL_BOOT_BAR_RECT;
    fc_canvas_round_rect(c, bar.x, bar.y, bar.w, bar.h, DL_BOOT_BAR_RADIUS, DL_BOOT_BAR_LINE, FC_GRAY_BLACK);
    fill_progress(c, BootStageDisplay);

    char ver[32];
    snprintf(ver, sizeof ver, "FangCunOS %s", fc_sys_os_version());
    fc_text_draw_box(c, desktop_rect((DlRect){ 0, DL_BOOT_VER_Y, DL_SCREEN_W, DL_BOOT_VER_SIZE }),
                      DL_BOOT_VER_SIZE, FcFontRegular, DL_BOOT_VER_GRAY, FcAlignCenter, ver);

    desktop_present(FcRefreshFull, NULL);
}

void boot_screen_step(BootStage stage) {
    FcCanvas* c = fc_gui_desktop_canvas();
    if (c == NULL || stage < BootStageDisplay || stage > BootStageDesktop) return;
    fill_progress(c, (int)stage);
    const DlRect area = DL_BOOT_BAR_AREA;
    desktop_present(FcRefreshFast, &area);
}
