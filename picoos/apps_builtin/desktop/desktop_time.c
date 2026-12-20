/*
 * Time settings page: five columns stepped with ▲ ▼, "保存" sets the clock,
 * "联网同步" syncs via NTP only when Wi-Fi is connected.
 */
#include <stdio.h>
#include <string.h>

#include "desktop_internal.h"
#include "pos_log.h"

static void now_text(char* out, size_t size) {
    PosSysStatus st;
    pos_sys_status(&st);
    if (st.time_valid) {
        dl_format_datetime_long(out, size, st.unix_sec);
    } else {
        snprintf(out, size, "时间未设置");
    }
}

void desktop_time_enter(Desktop* d) {
    PosSysStatus st;
    pos_sys_status(&st);
    dl_time_edit_init(&d->tedit, st.time_valid, st.unix_sec);
}

uint8_t desktop_time_buttons(void) {
    PosNetStatus st;
    pos_net_status(&st);
    uint8_t mask = 1u << 0;   // 保存
    if (st.available && st.connected && st.activity == PosNetIdle) mask |= 1u << 1;
    return mask;
}

static void draw_now(Desktop* d, PosCanvas* c) {
    now_text(d->tnow, sizeof d->tnow);
    desktop_fill(c, DL_TNOW_AREA, POS_GRAY_WHITE);
    desktop_text_box(c, DL_TNOW_AREA, DL_TNOW_SIZE, PosFontBold, POS_GRAY_BLACK, PosAlignCenter, d->tnow);
}

static void draw_number(const Desktop* d, PosCanvas* c, int col) {
    const DlRect r = dl_time_num(col);
    char text[8];
    dl_time_edit_field_text(&d->tedit, (DlTimeField)col, text, sizeof text);
    desktop_fill(c, r, POS_GRAY_WHITE);
    desktop_text_box(c, r, DL_TNUM_SIZE, PosFontBold, POS_GRAY_BLACK, PosAlignCenter, text);
}

static void draw_arrow(PosCanvas* c, DlRect r, bool up) {
    pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, DL_BUTTON_RADIUS, DL_BUTTON_LINE, POS_GRAY_BLACK);
    frame_triangle(c, (DlRect){ r.x + (r.w - 40) / 2, r.y + (r.h - 24) / 2, 40, 24 }, up);
}

void desktop_time_draw(Desktop* d, PosCanvas* c) {
    frame_draw(c, "时间设置", NULL, false, "返回");
    draw_now(d, c);
    pos_canvas_fill_rect(c, DL_MARGIN, DL_TNOW_Y + DL_TNOW_SIZE + 18, DL_SCREEN_W - 2 * DL_MARGIN, 2, 11);
    for (int col = 0; col < DL_TCOLS; col++) {
        draw_arrow(c, dl_time_up(col), true);
        draw_number(d, c, col);
        draw_arrow(c, dl_time_down(col), false);
        desktop_text_box(c, dl_time_label(col), DL_TLABEL_SIZE, PosFontRegular, DL_TLABEL_GRAY, PosAlignCenter,
                         dl_time_field_label((DlTimeField)col));
    }

    PosNetStatus st;
    pos_net_status(&st);
    char hint[96];
    if (st.activity == PosNetSyncing) {
        snprintf(hint, sizeof hint, "正在联网同步…");
    } else if (!st.connected) {
        snprintf(hint, sizeof hint, "未连接 Wi-Fi，请先在网络设置中连接");
    } else if (st.ever_synced) {
        char last[48];
        dl_fmt_last_sync(last, sizeof last, st.ever_synced, st.last_sync_local, (DlNetResult)st.last_result);
        snprintf(hint, sizeof hint, "上次同步：%s", last);
    } else {
        snprintf(hint, sizeof hint, "已连接 %s，可点击联网同步", st.ssid);
    }
    desktop_text_box(c, (DlRect){ DL_MARGIN, DL_TIME_HINT_Y, DL_SCREEN_W - 2 * DL_MARGIN, DL_TIME_HINT_SIZE + 8 },
                     DL_TIME_HINT_SIZE, PosFontRegular, DL_TLABEL_GRAY, PosAlignCenter, hint);

    const uint8_t mask = desktop_time_buttons();
    frame_big_button_styled(c, dl_big_button(DlViewTime, 0), "保存", FrameBtnPrimary, true);
    frame_big_button_styled(c, dl_big_button(DlViewTime, 1), st.activity == PosNetSyncing ? "同步中…" : "联网同步",
                            FrameBtnSecondary, (mask & 2u) != 0);
}

void desktop_time_step(Desktop* d, int col, int delta) {
    if (col < 0 || col >= DL_TCOLS) return;
    const bool day_too = dl_time_edit_step(&d->tedit, (DlTimeField)col, delta);
    PosCanvas* c = pos_gui_desktop_canvas();
    if (day_too) {
        for (int i = 0; i < DL_TCOLS; i++) draw_number(d, c, i);
        const DlRect row = DL_TNUM_ROW;
        desktop_present(PosRefreshFast, &row);
        return;
    }
    draw_number(d, c, col);
    const DlRect r = dl_time_num(col);
    desktop_present(PosRefreshFast, &r);
}

void desktop_time_tap_button(Desktop* d, int i) {
    if (i == 0) {
        const esp_err_t err = pos_time_set_local(dl_time_edit_unix(&d->tedit));
        if (err != ESP_OK) {
            POS_LOGW(DESKTOP_TAG, "set time failed: %d", (int)err);
            desktop_notice_show(d, "时间设置", "设置失败");
            return;
        }
        desktop_settings_return(d);
        desktop_notice_show(d, "时间设置", "时间已设置");
        return;
    }
    if (i == 1) {
        PosNetStatus st;
        pos_net_status(&st);
        if (!st.connected) {
            desktop_notice_show(d, "无法同步", "未连接 Wi-Fi，请先在网络设置中连接");
            return;
        }
        const esp_err_t err = desktop_net_sync(d);
        if (err != ESP_OK) {
            desktop_notice_show(d, "无法同步", err == ESP_ERR_NOT_FINISHED ? "网络正忙，请稍后再试" : "网络不可用");
            return;
        }
        desktop_redraw_page(d);
    }
}

void desktop_time_minute(Desktop* d) {
    char text[sizeof d->tnow];
    now_text(text, sizeof text);
    if (strcmp(text, d->tnow) == 0) return;
    draw_now(d, pos_gui_desktop_canvas());
    const DlRect area = DL_TNOW_AREA;
    desktop_present(PosRefreshFast, &area);
}
