/*
 * The app menu: a paged list of the apps on the card (M2 spec §8.3), opened from
 * the "应用" tile and drawn in the sub-page frame (M2.2 §4.1).
 */
#include <stdio.h>
#include <string.h>

#include "desktop_internal.h"
#include "pos_log.h"

#define ICON_BYTES (DL_ROW_ICON * DL_ROW_ICON / 2)

static void draw_icon(PosCanvas* c, int index, const PosAppInfo* app, DlRect r) {
    static uint8_t s_icon[ICON_BYTES];   // drawn from the desktop thread only
    if (app->has_icon && pos_apps_load_icon(index, s_icon, sizeof s_icon) == ESP_OK) {
        pos_canvas_bitmap_g4(c, r.x, r.y, r.w, r.h, s_icon);
        return;
    }
    // No icon, an invalid one (bad CRC) or a failed load: the drawn default icon.
    const DlDefaultIcon d = dl_default_icon(r);
    pos_canvas_round_rect(c, d.outer.x, d.outer.y, d.outer.w, d.outer.h, DL_DEFAULT_ICON_RADIUS,
                          DL_DEFAULT_ICON_LINE, POS_GRAY_BLACK);
    pos_canvas_rect(c, d.window.x, d.window.y, d.window.w, d.window.h, DL_DEFAULT_ICON_LINE, POS_GRAY_BLACK);
    desktop_fill(c, d.title, POS_GRAY_BLACK);
    for (int i = 0; i < 2; i++) desktop_fill(c, d.lines[i], POS_GRAY_BLACK);
}

// M5 (spec §4): a black "已停用" band across the bottom of the icon.
static void draw_disabled_mark(PosCanvas* c, DlRect icon) {
    const DlRect band = { icon.x, icon.y + icon.h - 30, icon.w, 30 };
    pos_canvas_fill_rect(c, band.x, band.y, band.w, band.h, POS_GRAY_BLACK);
    desktop_text_box(c, band, 20, PosFontBold, POS_GRAY_WHITE, PosAlignCenter, "已停用");
}

static void draw_row(PosCanvas* c, int slot, int index, bool rule_below) {
    PosAppInfo app;
    if (!pos_apps_get(index, &app)) return;
    const DlRect row = dl_menu_row(slot);
    draw_icon(c, index, &app, dl_menu_row_icon(slot));

    const bool off = !app.runnable || app.disabled;
    if (app.runnable && app.disabled) draw_disabled_mark(c, dl_menu_row_icon(slot));

    const int text_w = DL_SCREEN_W - DL_MARGIN - DL_ROW_TEXT_X;
    desktop_text_box(c, (DlRect){ DL_ROW_TEXT_X, row.y + 26, text_w, DL_ROW_NAME_SIZE }, DL_ROW_NAME_SIZE,
                     PosFontBold, off ? DL_ROW_NAME_GRAY_OFF : POS_GRAY_BLACK, PosAlignLeft, app.name);
    char sub[POS_APP_ID_MAX + 40];
    if (!app.runnable) {
        snprintf(sub, sizeof sub, "%s", app.reason);
    } else if (app.disabled) {
        snprintf(sub, sizeof sub, "%s", "已停用，点按可重新启用");
    } else {
        snprintf(sub, sizeof sub, "%s · %s", app.version, app.id);
    }
    desktop_text_box(c, (DlRect){ DL_ROW_TEXT_X, row.y + 78, text_w, DL_ROW_SUB_SIZE }, DL_ROW_SUB_SIZE,
                     PosFontRegular, app.runnable ? DL_ROW_SUB_GRAY : POS_GRAY_BLACK, PosAlignLeft, sub);
    if (rule_below) {
        pos_canvas_fill_rect(c, DL_MARGIN, row.y + row.h - DL_ROW_RULE_H, DL_SCREEN_W - 2 * DL_MARGIN,
                             DL_ROW_RULE_H, DL_ROW_RULE_GRAY);
    }
}

void desktop_menu_draw(Desktop* d, PosCanvas* c) {
    const int n = pos_apps_count();
    d->page = dl_page_clamp(d->page, n);
    char title[32];
    dl_format_menu_title(title, sizeof title, n);
    frame_draw(c, title, NULL, false, "返回");

    const int rows = dl_page_rows(d->page, n);
    if (rows == 0) {
        const char* msg;
        const char* hint;
        frame_card_empty(desktop_card_state(), &msg, &hint);
        frame_message(c, DL_ROW_Y0 + DL_ROWS_PER_PAGE * DL_ROW_H / 2, msg, hint);
    } else {
        const int first = dl_page_first(d->page);
        for (int i = 0; i < rows; i++) draw_row(c, i, first + i, i + 1 < rows);
    }
    frame_footer(c, d->page, dl_page_count(n));
}

void desktop_menu_tap_row(Desktop* d, int slot) {
    const int index = dl_page_first(d->page) + slot;
    PosAppInfo app;
    if (!pos_apps_get(index, &app)) return;
    if (!app.runnable) {
        desktop_notice_show(d, app.name, app.reason);
        return;
    }
    if (app.disabled) {
        // M5 (spec §4): enable it again after a confirmation; it is not started.
        char body[sizeof d->notice_body];
        snprintf(body, sizeof body, "%s 连续出错 2 次，已停用。重新启用？", app.name);
        snprintf(d->enable_id, sizeof d->enable_id, "%s", app.id);
        desktop_confirm_show(d, "重新启用", body, NoticeActEnable);
        return;
    }

    // Pressed feedback on this row only (Fast), leaving the rule below it alone.
    const DlRect row = dl_menu_row(slot);
    const DlRect band = { row.x, row.y, row.w, row.h - DL_ROW_RULE_H };
    PosCanvas* c = pos_gui_desktop_canvas();
    pos_canvas_invert_rect(c, band.x, band.y, band.w, band.h);
    desktop_present(PosRefreshFast, &band);

    char reason[96] = "";
    const esp_err_t err = pos_loader_launch(index, reason, sizeof reason);
    if (err == ESP_OK) {
        POS_LOGI(DESKTOP_TAG, "launched %s", app.id);
        d->app_running = true;
        dl_press_reset(&d->press);
        return;
    }
    POS_LOGW(DESKTOP_TAG, "launch %s failed: %d %s", app.id, (int)err, reason);
    pos_canvas_invert_rect(c, band.x, band.y, band.w, band.h);
    pos_sound_cue(PosSoundError);  // M3.4
    desktop_notice_show(d, "无法打开", reason[0] != '\0' ? reason : "未知错误");
}

void desktop_menu_enable(Desktop* d) {
    // Looked up by id: the list may have been rescanned while the question was up.
    const int n = pos_apps_count();
    for (int i = 0; i < n; i++) {
        PosAppInfo app;
        if (pos_apps_get(i, &app) && strcmp(app.id, d->enable_id) == 0) {
            const esp_err_t err = pos_apps_set_enabled(i, true);
            if (err != ESP_OK) POS_LOGW(DESKTOP_TAG, "enable %s failed: %d", app.id, (int)err);
            break;
        }
    }
    d->enable_id[0] = '\0';
    desktop_redraw_page(d);
}
