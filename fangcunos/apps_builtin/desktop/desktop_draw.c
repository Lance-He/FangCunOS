/*
 * Desktop drawing: status bar (title, tiered Wi-Fi icon, rounded battery),
 * home page (hero clock, editorial divider & ambient status, 3 rounded tiles,
 * key hint), notice dialog (primary OK button), whole-page draw.
 */
#include <stdio.h>
#include <string.h>

#include "desktop_internal.h"
#include "fc_link.h"
#include "fc_log.h"

FcRect desktop_rect(DlRect r) {
    return (FcRect){ (int16_t)r.x, (int16_t)r.y, (int16_t)r.w, (int16_t)r.h };
}

void desktop_present(FcRefresh mode, const DlRect* area) {
    FcRect pr;
    const FcRect* p = NULL;
    if (area != NULL) {
        pr = desktop_rect(*area);
        p = &pr;
    }
    const esp_err_t err = fc_gui_desktop_update(mode, p);
    if (err != ESP_OK) FC_LOGW(DESKTOP_TAG, "update mode=%d failed: %d", (int)mode, (int)err);
}

void desktop_text_box(FcCanvas* c, DlRect r, int size, FcFontStyle style, uint8_t gray, FcAlign align,
                      const char* s) {
    fc_text_draw_box(c, desktop_rect(r), size, style, gray, align, s);
}

void desktop_fill(FcCanvas* c, DlRect r, uint8_t gray) {
    fc_canvas_fill_rect(c, r.x, r.y, r.w, r.h, gray);
}

DlRect desktop_union(DlRect a, DlRect b) {
    if (a.w <= 0 || a.h <= 0) return b;
    if (b.w <= 0 || b.h <= 0) return a;
    const int x0 = a.x < b.x ? a.x : b.x;
    const int y0 = a.y < b.y ? a.y : b.y;
    const int x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    const int y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    return (DlRect){ x0, y0, x1 - x0, y1 - y0 };
}

void desktop_present_feedback(const DlRect* area) {
    const FcRect r = desktop_rect(*area);
    const esp_err_t err = fc_gui_desktop_feedback(&r);
    if (err != ESP_OK) FC_LOGW(DESKTOP_TAG, "feedback failed: %d", (int)err);
}

bool desktop_clock_texts(char* time_text, size_t time_size, char* date_text, size_t date_size) {
    FcSysStatus st;
    fc_sys_status(&st);
    if (!st.time_valid) {
        snprintf(time_text, time_size, "FangCunOS");
        snprintf(date_text, date_size, "时间未设置");
        return false;
    }
    DlDateTime dt;
    dl_datetime_from_unix(st.unix_sec, &dt);
    dl_format_time(time_text, time_size, &dt);
    dl_format_date(date_text, date_size, &dt);
    return true;
}

DlCardState desktop_card_state(void) {
    FcSysStatus st;
    fc_sys_status(&st);
    return dl_card_state(st.card_present, st.card_mounted, st.card_needs_format);
}

/* ---- Status bar ---- */

typedef struct {
    char text[16];
    bool valid;
    int percent;
    bool wifi_connected;
    int wifi_arcs;
    bool pc;            ///< M4: PC connection mode (fc_link_status().client_active)
} BarState;

static void bar_state(BarState* b) {
    FcSysStatus st;
    fc_sys_status(&st);
    FcNetStatus net;
    fc_net_status(&net);
    b->valid = st.battery_valid;
    b->percent = st.battery_percent;
    b->wifi_connected = net.connected;
    b->wifi_arcs = net.connected ? dl_wifi_arcs(net.rssi) : 0;
    FcLinkStatus link;
    fc_link_status(&link);
    b->pc = link.client_active;
    dl_bar_battery_text(b->text, sizeof b->text, st.battery_valid, st.battery_percent, st.charging);
}

void desktop_bar_signature(char* out, size_t size) {
    BarState b;
    bar_state(&b);
    snprintf(out, size, "%s|%d|%d|%d|%d", b.text, b.valid ? b.percent : -1, b.wifi_connected ? 1 : 0, b.wifi_arcs,
             b.pc ? 1 : 0);
}

// M4: PC connection mark, a small monitor (canvas primitives, no font glyph).
static void draw_pc_icon(FcCanvas* c, DlRect r) {
    fc_canvas_round_rect(c, r.x, r.y, r.w, r.h - 8, 3, 3, FC_GRAY_BLACK);
    fc_canvas_fill_rect(c, r.x + r.w / 2 - 2, r.y + r.h - 8, 4, 5, FC_GRAY_BLACK);
    fc_canvas_fill_rect(c, r.x + r.w / 2 - 9, r.y + r.h - 3, 18, 3, FC_GRAY_BLACK);
}

void desktop_draw_wifi_icon(FcCanvas* c, DlRect r, bool connected, int active_arcs) {
    const int dot_r = r.h >= 40 ? 4 : 3;
    const int thick = r.h >= 40 ? 4 : 3;
    const int cx = r.x + r.w / 2;
    const int cy = r.y + r.h - dot_r - 2;
    const int r_max = r.h - dot_r - 5;
    const int radii[3] = { r_max / 3 + 1, r_max * 2 / 3, r_max };

    fc_canvas_circle(c, cx, cy, dot_r, 0, connected ? FC_GRAY_BLACK : 4);
    for (int i = 0; i < 3; i++) {
        const int r_out = radii[i];
        const int r_in = r_out - (thick - 1);
        const int r_out2 = r_out * r_out;
        const int r_in2 = r_in > 0 ? r_in * r_in : 0;
        const uint8_t gray = connected ? ((i < active_arcs) ? FC_GRAY_BLACK : 10) : 5;
        for (int dy = -r_out; dy < 0; dy++) {
            const int ady = -dy;
            for (int dx = -ady; dx <= ady; dx++) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= r_in2 && d2 <= r_out2) fc_canvas_pixel(c, cx + dx, cy + dy, gray);
            }
        }
    }
    if (!connected) {
        const int pad = r.h >= 40 ? 4 : 2;
        fc_canvas_line(c, r.x + pad, r.y + pad - 1, r.x + r.w - pad - 1, r.y + r.h - pad, thick + 3,
                        FC_GRAY_WHITE);
        fc_canvas_line(c, r.x + pad + 1, r.y + pad, r.x + r.w - pad - 2, r.y + r.h - pad - 1, thick,
                        FC_GRAY_BLACK);
    }
}

static void draw_status_bar(FcCanvas* c) {
    fc_canvas_fill_rect(c, 0, 0, DL_SCREEN_W, DL_BAR_H, FC_GRAY_WHITE);
    const int title_w = fc_text_width(DL_BAR_TITLE_SIZE, FcFontBold, "FangCunOS");
    desktop_text_box(c, (DlRect){ DL_BAR_SIDE, 0, title_w + 8, DL_BAR_H }, DL_BAR_TITLE_SIZE, FcFontBold,
                     FC_GRAY_BLACK, FcAlignLeft, "FangCunOS");
    BarState s;
    bar_state(&s);
    desktop_draw_wifi_icon(c, dl_bar_wifi(title_w), s.wifi_connected, s.wifi_arcs);
    if (s.pc) draw_pc_icon(c, dl_bar_pc(title_w));

    const int text_w = fc_text_width(DL_BAR_TEXT_SIZE, FcFontRegular, s.text);
    const DlBarBattery b = dl_bar_battery(text_w, s.valid, s.percent);
    desktop_text_box(c, b.text, DL_BAR_TEXT_SIZE, FcFontRegular, FC_GRAY_BLACK, FcAlignRight, s.text);
    fc_canvas_round_rect(c, b.body.x, b.body.y, b.body.w, b.body.h, DL_BAR_BATT_RADIUS, DL_BAR_BATT_LINE,
                          FC_GRAY_BLACK);
    desktop_fill(c, b.tip, FC_GRAY_BLACK);
    if (b.fill.w > 0) desktop_fill(c, b.fill, FC_GRAY_BLACK);
    fc_canvas_fill_rect(c, 0, DL_BAR_H, DL_SCREEN_W, DL_BAR_LINE, FC_GRAY_BLACK);
}

void desktop_draw_bar(Desktop* d) {
    draw_status_bar(fc_gui_desktop_canvas());
    desktop_bar_signature(d->bar_sig, sizeof d->bar_sig);
}

/* ---- Tiles & ambient status ---- */

static int runnable_apps(void) {
    int n = 0;
    const int count = fc_apps_count();
    for (int i = 0; i < count; i++) {
        FcAppInfo app;
        if (fc_apps_get(i, &app) && app.runnable) n++;
    }
    return n;
}

void desktop_home_sub_signature(char* out, size_t size) {
    FcSysStatus st;
    fc_sys_status(&st);
    FcNetStatus net;
    fc_net_status(&net);
    const int n = runnable_apps();
    if (net.connected) {
        if (st.card_mounted) {
            snprintf(out, size, "%s · %d 个应用", net.ssid, n);
        } else {
            snprintf(out, size, "已连接 %s", net.ssid);
        }
    } else if (st.card_mounted) {
        snprintf(out, size, "TF 卡已挂载 · %d 个应用", n);
    } else {
        snprintf(out, size, "阅读 · 专注 · 极简墨水桌面");
    }
}

void desktop_draw_home_sub(Desktop* d) {
    FcCanvas* c = fc_gui_desktop_canvas();
    desktop_home_sub_signature(d->home_sub_sig, sizeof d->home_sub_sig);
    desktop_fill(c, DL_HOME_SUB_AREA, FC_GRAY_WHITE);
    desktop_text_box(c, (DlRect){ DL_MARGIN, DL_HOME_SUB_Y, DL_SCREEN_W - 2 * DL_MARGIN, DL_HOME_SUB_SIZE + 8 },
                     DL_HOME_SUB_SIZE, FcFontRegular, DL_HOME_SUB_GRAY, FcAlignCenter, d->home_sub_sig);
}

static void tile_texts(DlTileText t[DL_TILES], FcNetStatus* net_out) {
    FcSysStatus st;
    fc_sys_status(&st);
    FcNetStatus net;
    fc_net_status(&net);
    dl_tile_settings(&t[DlTileSettings], fc_sys_healthy());
    dl_tile_net(&t[DlTileNet], net.available, net.connected);
    dl_tile_tf(&t[DlTileTf], dl_card_state(st.card_present, st.card_mounted, st.card_needs_format),
               st.card_free_bytes);
    dl_tile_apps(&t[DlTileApps], st.card_mounted, runnable_apps());
    if (net_out != NULL) *net_out = net;
}

void desktop_tiles_signature(char* out, size_t size) {
    DlTileText t[DL_TILES];
    FcNetStatus net;
    tile_texts(t, &net);
    const int arcs = net.connected ? dl_wifi_arcs(net.rssi) : 0;
    snprintf(out, size, "%s|%s|%s|%s|%s|%d|%d", t[0].value, t[0].label, t[1].value, t[2].value, t[3].value,
             t[DlTileTf].slash, arcs);
}

static void draw_line(FcCanvas* c, DlLine l) {
    fc_canvas_line(c, l.x0, l.y0, l.x1, l.y1, DL_ICON_LINE, FC_GRAY_BLACK);
}

static void draw_gear_icon(FcCanvas* c, DlRect area) {
    const int cx = area.x + area.w / 2;
    const int cy = area.y + area.h / 2;
    fc_canvas_line(c, cx - 24, cy, cx + 24, cy, 7, FC_GRAY_BLACK);
    fc_canvas_line(c, cx, cy - 24, cx, cy + 24, 7, FC_GRAY_BLACK);
    fc_canvas_line(c, cx - 17, cy - 17, cx + 17, cy + 17, 7, FC_GRAY_BLACK);
    fc_canvas_line(c, cx - 17, cy + 17, cx + 17, cy - 17, 7, FC_GRAY_BLACK);
    fc_canvas_circle(c, cx, cy, 18, 0, FC_GRAY_BLACK);
    fc_canvas_circle(c, cx, cy, 9, 0, FC_GRAY_WHITE);
}

void desktop_draw_signal(FcCanvas* c, DlRect area, bool small, int filled) {
    const DlSignalIcon s = dl_signal_icon(area, small);
    for (int i = 0; i < 4; i++) {
        const DlRect b = s.bars[i];
        if (i < filled) {
            desktop_fill(c, b, FC_GRAY_BLACK);
        } else {
            fc_canvas_rect(c, b.x, b.y, b.w, b.h, small ? 2 : DL_ICON_LINE, FC_GRAY_BLACK);
        }
    }
}

static void draw_sd_icon(FcCanvas* c, DlRect area, bool slash) {
    const DlSdIcon s = dl_sd_icon(area);
    for (int i = 0; i < 5; i++) draw_line(c, s.edges[i]);
    for (int i = 0; i < 4; i++) desktop_fill(c, s.fingers[i], FC_GRAY_BLACK);
    if (slash) {
        fc_canvas_line(c, s.slash.x0, s.slash.y0, s.slash.x1, s.slash.y1, 7, FC_GRAY_WHITE);
        draw_line(c, s.slash);
    }
}

static void draw_apps_icon(FcCanvas* c, DlRect area) {
    for (int i = 0; i < 4; i++) {
        const DlRect cell = dl_apps_icon_cell(area, i);
        fc_canvas_round_rect(c, cell.x, cell.y, cell.w, cell.h, 6, i == 3 ? 3 : 0, FC_GRAY_BLACK);
    }
}

static void draw_tiles(FcCanvas* c) {
    DlTileText t[DL_TILES];
    FcNetStatus net;
    tile_texts(t, &net);
    for (int i = 0; i < DL_TILES; i++) {
        const DlRect r = dl_tile_rect(i);
        const DlRect icon = dl_tile_icon(i);
        fc_canvas_round_rect(c, r.x, r.y, r.w, r.h, DL_TILE_RADIUS, DL_TILE_LINE, FC_GRAY_BLACK);
        switch (i) {
        case DlTileSettings: draw_gear_icon(c, icon); break;
        case DlTileNet:
            desktop_draw_wifi_icon(c, (DlRect){ icon.x + 2, icon.y + 6, 52, 44 }, net.connected,
                                   net.connected ? dl_wifi_arcs(net.rssi) : 0);
            break;
        case DlTileTf: draw_sd_icon(c, icon, t[i].slash); break;
        default: draw_apps_icon(c, icon); break;
        }
        desktop_text_box(c, dl_tile_value_box(i), DL_TILE_VALUE_SIZE, FcFontBold, FC_GRAY_BLACK, FcAlignCenter,
                         t[i].value);
        desktop_text_box(c, dl_tile_label_box(i), DL_TILE_LABEL_SIZE, FcFontRegular, DL_TILE_LABEL_GRAY,
                         FcAlignCenter, t[i].label);
    }
}

void desktop_draw_tiles(Desktop* d) {
    FcCanvas* c = fc_gui_desktop_canvas();
    desktop_fill(c, DL_TILE_ROW_AREA, FC_GRAY_WHITE);
    draw_tiles(c);
    desktop_tiles_signature(d->tiles_sig, sizeof d->tiles_sig);
}

/* ---- Home ---- */

void desktop_draw_clock(Desktop* d) {
    FcCanvas* c = fc_gui_desktop_canvas();
    d->clock_valid = desktop_clock_texts(d->clock_time, sizeof d->clock_time, d->clock_date,
                                         sizeof d->clock_date);
    desktop_fill(c, DL_CLOCK_AREA, FC_GRAY_WHITE);
    const DlRect time_box = { 0, DL_TIME_Y, DL_SCREEN_W, DL_TIME_SIZE };
    const DlRect date_box = { 0, DL_DATE_Y, DL_SCREEN_W, DL_DATE_SIZE };
    if (d->clock_valid) {
        desktop_text_box(c, time_box, DL_TIME_SIZE, FcFontBold, FC_GRAY_BLACK, FcAlignCenter, d->clock_time);
        desktop_text_box(c, date_box, DL_DATE_SIZE, FcFontRegular, FC_GRAY_BLACK, FcAlignCenter, d->clock_date);
    } else {
        desktop_text_box(c, time_box, DL_TIME_INVALID_SIZE, FcFontBold, FC_GRAY_BLACK, FcAlignCenter,
                         d->clock_time);
        desktop_text_box(c, date_box, DL_DATE_INVALID_SIZE, FcFontRegular, DL_DATE_INVALID_GRAY, FcAlignCenter,
                         d->clock_date);
    }
}

static void draw_side_key_notch(FcCanvas* c) {
    fc_canvas_fill_rect(c, DL_SIDE_NOTCH_ECHO_X, DL_SIDE_NOTCH_ECHO_Y, DL_SIDE_NOTCH_ECHO_W,
                         DL_SIDE_NOTCH_ECHO_H, DL_SIDE_NOTCH_ECHO_GRAY);
    fc_canvas_round_rect(c, DL_SIDE_NOTCH_X, DL_SIDE_NOTCH_Y, DL_SIDE_NOTCH_W * 2, DL_SIDE_NOTCH_H,
                          DL_SIDE_NOTCH_RADIUS, 0, FC_GRAY_BLACK);
    fc_canvas_fill_rect(c, DL_SIDE_NOTCH_RIDGE_X, DL_SIDE_NOTCH_RIDGE_Y, DL_SIDE_NOTCH_RIDGE_W,
                         DL_SIDE_NOTCH_RIDGE_H, FC_GRAY_WHITE);
}

static void draw_home_chrome(Desktop* d, FcCanvas* c) {
    desktop_draw_clock(d);
    fc_canvas_fill_rect(c, (DL_SCREEN_W - DL_HOME_RULE_W) / 2, DL_HOME_RULE_Y, DL_HOME_RULE_W, DL_HOME_RULE_H,
                         10);
    desktop_draw_home_sub(d);
    draw_tiles(c);
    draw_side_key_notch(c);
}

/* ---- Notice box ---- */

static void draw_notice(const Desktop* d, FcCanvas* c) {
    const DlRect box = DL_NOTICE_BOX;
    fc_canvas_round_rect(c, box.x, box.y, box.w, box.h, DL_NOTICE_RADIUS, 0, FC_GRAY_WHITE);
    fc_canvas_round_rect(c, box.x, box.y, box.w, box.h, DL_NOTICE_RADIUS, DL_NOTICE_LINE, FC_GRAY_BLACK);
    desktop_text_box(c, (DlRect){ box.x + 24, DL_NOTICE_TITLE_Y, box.w - 48, DL_NOTICE_TITLE_SIZE },
                     DL_NOTICE_TITLE_SIZE, FcFontBold, FC_GRAY_BLACK, FcAlignCenter, d->notice_title);
    fc_canvas_fill_rect(c, box.x + 28, DL_NOTICE_RULE_Y, box.w - 56, 2, 11);
    fc_text_draw_wrapped(c, desktop_rect(DL_NOTICE_BODY), DL_NOTICE_BODY_SIZE, FcFontRegular, FC_GRAY_BLACK,
                          FcAlignCenter, DL_NOTICE_BODY_LINES, d->notice_body);
    if (d->notice_cancel) {
        frame_button_styled(c, DL_NOTICE_CANCEL, "取消", FrameBtnSecondary, true);
        frame_button_styled(c, DL_NOTICE_OK2, "确定", FrameBtnPrimary, true);
    } else {
        frame_button_styled(c, DL_NOTICE_OK, "确定", FrameBtnPrimary, true);
    }
}

/* ---- Whole page ---- */

void desktop_draw_all(Desktop* d) {
    FcCanvas* c = fc_gui_desktop_canvas();
    fc_canvas_clear(c, FC_GRAY_WHITE);
    desktop_draw_bar(d);
    switch (d->view) {
    case DlViewHome: draw_home_chrome(d, c); break;
    case DlViewMenu: desktop_menu_draw(d, c); break;
    case DlViewSettings: desktop_settings_draw(d, c); break;
    case DlViewSys: desktop_sys_draw(d, c); break;
    case DlViewCard: desktop_card_draw(d, c); break;
    case DlViewNet: desktop_net_draw(d, c); break;
    case DlViewScan: desktop_scan_draw(d, c); break;
    case DlViewPass: desktop_pass_draw(d, c); break;
    case DlViewLock: desktop_lock_draw(d, c); break;
    case DlViewTime: desktop_time_draw(d, c); break;
    case DlViewOption: desktop_option_draw(d, c); break;
    case DlViewSound: desktop_sound_draw(d, c); break;
    case DlViewLink: desktop_link_draw(d, c); break;
    }
    if (d->notice_open) draw_notice(d, c);
    if (d->link_open) desktop_link_prompt_draw(d, c);  // M4: over a notice too
    desktop_tiles_signature(d->tiles_sig, sizeof d->tiles_sig);
    desktop_home_sub_signature(d->home_sub_sig, sizeof d->home_sub_sig);
    desktop_net_signature(d->net_sig, sizeof d->net_sig);
    desktop_settings_signature(d, d->settings_sig, sizeof d->settings_sig);
    d->drawn_card = desktop_card_state();
    d->drawn_mask = desktop_hit_state(d).big_mask;
}
