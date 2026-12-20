/*
 * Network settings page (M3.5: auto-connect switch, status card, saved networks
 * with "忘记"), scan list (saved networks connect without the password page) and
 * password keyboard.
 *
 * Scans, connects, disconnects, reconnects and syncs are asynchronous: the desktop
 * starts one, remembers it in Desktop.net_wait and finishes it on the PosSysEventNet
 * whose status shows the service no longer busy with it.
 *
 * Time sync is triggered from Time Settings (desktop_time.c), not here.
 *
 * The password is held only in Desktop.kb. It is never logged, never shown on
 * another page, and wiped whenever the password page is left.
 */
#include <stdio.h>
#include <string.h>

#include "desktop_internal.h"
#include "pos_log.h"

/* ---- Network settings page ---- */

static bool net_idle(const PosNetStatus* st) {
    return st->activity == PosNetIdle;
}

uint8_t desktop_net_buttons(void) {
    PosNetStatus st;
    pos_net_status(&st);
    uint8_t mask = 1u << 2;                               // auto-connect switch: always
    if (st.available && net_idle(&st)) mask |= 1u << 0;   // 选择网络
    if (st.connected && net_idle(&st)) mask |= 1u << 1;   // 断开连接
    else if (!st.connected && st.configured && st.available && net_idle(&st)) mask |= 1u << 1;  // 连接网络
    return mask;
}

static const char* net_signal_label(int rssi) {
    switch (dl_signal_level(rssi)) {
    case DlSignalStrong: return "信号强";
    case DlSignalMedium: return "信号中";
    default: return "信号弱";
    }
}

static bool wifi_auto_on(void) { return pos_setting_get(PosSettingWifiAuto) != 0u; }

int desktop_net_saved_rows(Desktop* d) {
    d->saved_count = pos_net_saved_list(d->saved, POS_NET_SAVED_MAX);
    if (d->saved_count < 0) d->saved_count = 0;
    if (d->saved_count > DL_NET_SAVED_ROWS) d->saved_count = DL_NET_SAVED_ROWS;
    return d->saved_count;
}

void desktop_net_signature(char* out, size_t size) {
    PosNetStatus st;
    pos_net_status(&st);
    const int arcs = st.connected ? dl_wifi_arcs(st.rssi) : 0;
    int used = snprintf(out, size, "%d|%d|%d|%s|%d|%d|%d|%d", st.available, st.configured, st.connected, st.ssid,
                        (int)st.activity, (int)st.last_result, arcs, wifi_auto_on() ? 1 : 0);
    char saved[POS_NET_SAVED_MAX][POS_NET_SSID_MAX + 1];
    const int n = pos_net_saved_list(saved, POS_NET_SAVED_MAX);
    for (int i = 0; i < n && used >= 0 && (size_t)used < size; i++) {
        const int k = snprintf(out + used, size - (size_t)used, "|%s", saved[i]);
        if (k < 0) break;
        used += k;
    }
}

static void draw_auto_row(PosCanvas* c) {
    const DlRect row = DL_NET_AUTO_ROW;
    const int text_w = DL_RIGHT - DL_SWITCH_W - 24 - DL_MARGIN;
    desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + 10, text_w, DL_ROW_NAME_SIZE + 4 }, DL_ROW_NAME_SIZE, PosFontBold,
                     POS_GRAY_BLACK, PosAlignLeft, "自动连接");
    desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + 52, text_w, DL_ROW_SUB_SIZE + 4 }, DL_ROW_SUB_SIZE,
                     PosFontRegular, DL_ROW_SUB_GRAY, PosAlignLeft, "开机、唤醒和断线后连接信号最强的已保存网络");
    desktop_draw_switch(c, row, wifi_auto_on());
}

static void draw_saved(Desktop* d, PosCanvas* c, const PosNetStatus* st) {
    frame_info_group_rect(c, (DlRect){ DL_MARGIN, DL_NET_SAVED_TITLE_Y, DL_SCREEN_W - 2 * DL_MARGIN, 48 },
                          "已保存的网络");
    const int n = desktop_net_saved_rows(d);
    if (n == 0) {
        const DlRect row = dl_net_saved_row(0);
        desktop_text_box(c, (DlRect){ DL_MARGIN, row.y, DL_SCREEN_W - 2 * DL_MARGIN, row.h }, DL_ROW_SUB_SIZE,
                         PosFontRegular, DL_ROW_SUB_GRAY, PosAlignLeft, "还没有保存的网络");
        return;
    }
    const bool idle = net_idle(st);
    for (int i = 0; i < n; i++) {
        const DlRect row = dl_net_saved_row(i);
        const DlRect forget = dl_net_forget_button(i);
        const bool current = st->connected && strcmp(st->ssid, d->saved[i]) == 0;
        const int text_w = forget.x - 24 - DL_MARGIN;
        desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + (current ? 8 : 0), text_w, current ? 40 : row.h },
                         DL_ROW_NAME_SIZE - 4, PosFontBold, POS_GRAY_BLACK, PosAlignLeft, d->saved[i]);
        if (current) {
            desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + 46, text_w, DL_ROW_SUB_SIZE }, DL_ROW_SUB_SIZE - 2,
                             PosFontRegular, DL_ROW_SUB_GRAY, PosAlignLeft, "已连接");
        }
        frame_button_styled(c, forget, "忘记", FrameBtnDestructive, idle);
        if (i + 1 < n) {
            pos_canvas_fill_rect(c, DL_MARGIN, row.y + row.h - DL_ROW_RULE_H, DL_SCREEN_W - 2 * DL_MARGIN,
                                 DL_ROW_RULE_H, DL_ROW_RULE_GRAY);
        }
    }
}

void desktop_net_draw(Desktop* d, PosCanvas* c) {
    PosNetStatus st;
    pos_net_status(&st);
    frame_draw(c, "网络设置", NULL, false, "返回");
    draw_auto_row(c);

    const DlRect card = DL_NET_CARD;
    pos_canvas_round_rect(c, card.x, card.y, card.w, card.h, DL_NET_CARD_RADIUS, DL_BUTTON_LINE, POS_GRAY_BLACK);
    const int arcs = st.connected ? dl_wifi_arcs(st.rssi) : 0;
    const DlRect wifi_box = { card.x + 28, card.y + (card.h - 56) / 2, 64, 56 };
    desktop_draw_wifi_icon(c, wifi_box, st.connected, arcs);

    const int text_x = wifi_box.x + wifi_box.w + 28;
    const int text_w = card.x + card.w - 24 - text_x;
    desktop_text_box(c, (DlRect){ text_x, card.y + 24, text_w, 42 }, 36, PosFontBold, POS_GRAY_BLACK, PosAlignLeft,
                     dl_fmt_net_conn_state(st.available, st.connected, (int)st.activity));
    char sub[96];
    if (st.connected) {
        snprintf(sub, sizeof sub, "%s · %s", st.ssid[0] != '\0' ? st.ssid : "已连接",
                 st.rssi < 0 ? net_signal_label(st.rssi) : "信号强");
    } else if (st.configured) {
        snprintf(sub, sizeof sub, "%s", st.ssid);
    } else {
        snprintf(sub, sizeof sub, "点击下方选择网络");
    }
    desktop_text_box(c, (DlRect){ text_x, card.y + 82, text_w, 34 }, 28, PosFontRegular, 4, PosAlignLeft, sub);

    const uint8_t mask = desktop_net_buttons();
    frame_big_button_styled(c, dl_big_button(DlViewNet, 0), "选择网络",
                            st.configured ? FrameBtnSecondary : FrameBtnPrimary, (mask & (1u << 0)) != 0);
    if (st.connected) {
        frame_big_button_styled(c, dl_big_button(DlViewNet, 1), "断开连接", FrameBtnSecondary, (mask & (1u << 1)) != 0);
    } else if (st.configured) {
        frame_big_button_styled(c, dl_big_button(DlViewNet, 1), "连接网络", FrameBtnPrimary, (mask & (1u << 1)) != 0);
    }
    draw_saved(d, c, &st);
}

esp_err_t desktop_net_sync(Desktop* d) {
    const esp_err_t err = pos_net_sync_start();
    if (err == ESP_OK) {
        d->net_wait = NetWaitSync;
    } else {
        POS_LOGW(DESKTOP_TAG, "sync not started: %d", (int)err);
    }
    return err;
}

static const char* busy_text(esp_err_t err) {
    return err == ESP_ERR_NOT_FINISHED ? "网络正忙，请稍后再试" : "网络不可用";
}

void desktop_net_tap_button(Desktop* d, int i) {
    switch (i) {
    case 0:
        desktop_scan_start(d);
        desktop_show(d, DlViewScan);
        break;
    case 1: {
        PosNetStatus st;
        pos_net_status(&st);
        if (st.connected) {
            const esp_err_t err = pos_net_disconnect();
            if (err != ESP_OK) {
                desktop_notice_show(d, "断开连接", busy_text(err));
            } else {
                desktop_redraw_page(d);
            }
        } else if (st.configured) {
            const esp_err_t err = pos_net_reconnect_start();
            if (err != ESP_OK) {
                desktop_notice_show(d, "无法连接", busy_text(err));
            } else {
                d->net_wait = NetWaitConnect;
                desktop_redraw_page(d);
            }
        }
        break;
    }
    case 2: {
        // The same setting as "Wi-Fi 自动连接" in the settings menu.
        const esp_err_t err = pos_setting_set(PosSettingWifiAuto, wifi_auto_on() ? 0u : 1u);
        if (err != ESP_OK) {
            desktop_notice_show(d, "提示", "保存失败，重启后可能恢复原值");
        } else {
            desktop_redraw_page(d);
        }
        break;
    }
    default: break;
    }
}

void desktop_net_tap_row(Desktop* d, int slot) {
    if (slot < 0 || slot >= d->saved_count) return;
    PosNetStatus st;
    pos_net_status(&st);
    if (!net_idle(&st)) return;   // "忘记" is drawn disabled
    frame_feedback(dl_net_forget_button(slot));
    snprintf(d->forget_ssid, sizeof d->forget_ssid, "%s", d->saved[slot]);
    char body[128];
    snprintf(body, sizeof body, "删除保存的网络 “%s”，之后不再自动连接。", d->forget_ssid);
    desktop_confirm_show(d, "忘记此网络", body, NoticeActForget);
}

void desktop_net_forget(Desktop* d) {
    const esp_err_t err = pos_net_forget_ssid(d->forget_ssid);
    d->forget_ssid[0] = '\0';
    if (err != ESP_OK) {
        POS_LOGW(DESKTOP_TAG, "forget failed: %d", (int)err);
        desktop_notice_show(d, "忘记此网络", "无法删除，请稍后再试");
        return;
    }
    desktop_redraw_page(d);
}

/* ---- Scan list ---- */

void desktop_scan_start(Desktop* d) {
    d->ap_count = 0;
    d->page = 0;
    const esp_err_t err = pos_net_scan_start();
    if (err == ESP_OK || (err == ESP_ERR_NOT_FINISHED && d->net_wait == NetWaitScan)) {
        d->scan = ScanRunning;
        d->net_wait = NetWaitScan;
        return;
    }
    POS_LOGW(DESKTOP_TAG, "scan not started: %d", (int)err);
    d->scan = ScanFailed;
}

int desktop_scan_rows(const Desktop* d) {
    return d->scan == ScanDone ? dl_page_rows(d->page, d->ap_count) : 0;
}

static void draw_scan_row(PosCanvas* c, int slot, const PosNetAp* ap, bool saved, bool rule_below) {
    const DlRect row = dl_menu_row(slot);
    const DlRect sig = dl_scan_row_signal(slot);
    const int text_w = sig.x - 24 - DL_MARGIN;
    desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + 26, text_w, DL_ROW_NAME_SIZE }, DL_ROW_NAME_SIZE, PosFontBold,
                     POS_GRAY_BLACK, PosAlignLeft, ap->ssid);
    char plain[48];
    dl_fmt_ap_detail(plain, sizeof plain, ap->rssi, ap->secured);
    char detail[64];
    snprintf(detail, sizeof detail, "%s%s", saved ? "已保存 · " : "", plain);
    desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + 78, text_w, DL_ROW_SUB_SIZE }, DL_ROW_SUB_SIZE,
                     PosFontRegular, DL_ROW_SUB_GRAY, PosAlignLeft, detail);
    desktop_draw_signal(c, sig, true, dl_signal_bars(dl_signal_level(ap->rssi)));
    if (rule_below) {
        pos_canvas_fill_rect(c, DL_MARGIN, row.y + row.h - DL_ROW_RULE_H, DL_SCREEN_W - 2 * DL_MARGIN,
                             DL_ROW_RULE_H, DL_ROW_RULE_GRAY);
    }
}

void desktop_scan_draw(Desktop* d, PosCanvas* c) {
    frame_draw(c, "选择网络", "重新扫描", d->scan != ScanRunning, "返回");
    const int mid = DL_ROW_Y0 + DL_ROWS_PER_PAGE * DL_ROW_H / 2;
    static const char k_hint[] = "点 “重新扫描” 再试一次";
    if (d->scan == ScanRunning) {
        frame_message(c, mid, "正在扫描…", NULL);
        return;
    }
    if (d->scan == ScanFailed) {
        frame_message(c, mid, "无法扫描", k_hint);
        return;
    }
    if (d->ap_count == 0) {
        frame_message(c, mid, "没有找到网络", k_hint);
        return;
    }
    d->page = dl_page_clamp(d->page, d->ap_count);
    const int rows = dl_page_rows(d->page, d->ap_count);
    const int first = dl_page_first(d->page);
    for (int i = 0; i < rows; i++) {
        const PosNetAp* ap = &d->aps[first + i];
        draw_scan_row(c, i, ap, ap->saved, i + 1 < rows);
    }
    frame_footer(c, d->page, dl_page_count(d->ap_count));
}

static bool pass_connect(Desktop* d) {
    const esp_err_t err = d->pass_saved ? pos_net_connect_saved(d->pass_ssid)
                                        : pos_net_connect_start(d->pass_ssid, d->pass_open ? "" : d->kb.text);
    if (err != ESP_OK) {
        POS_LOGW(DESKTOP_TAG, "connect not started: %d", (int)err);   // never the password
        snprintf(d->pass_error, sizeof d->pass_error, "%s", busy_text(err));
        return false;
    }
    d->net_wait = NetWaitConnect;
    d->pass_stage = PassConnecting;
    d->pass_error[0] = '\0';
    return true;
}

void desktop_scan_tap_row(Desktop* d, int slot) {
    const int index = dl_page_first(d->page) + slot;
    if (d->scan != ScanDone || index < 0 || index >= d->ap_count) return;
    const PosNetAp* ap = &d->aps[index];

    const DlRect row = dl_menu_row(slot);
    frame_feedback((DlRect){ row.x, row.y, row.w, row.h - DL_ROW_RULE_H });

    desktop_pass_wipe(d);
    snprintf(d->pass_ssid, sizeof d->pass_ssid, "%s", ap->ssid);
    // M3.5: a saved network connects with its stored password, no password page.
    d->pass_saved = ap->saved;
    d->pass_open = !ap->secured || ap->saved;
    d->pass_stage = PassInput;
    if (!d->pass_open) {
        desktop_show(d, DlViewPass);
        return;
    }
    if (pass_connect(d)) {
        desktop_show(d, DlViewPass);
    } else {
        desktop_notice_show(d, "无法连接", d->pass_error);
    }
}

/* ---- Password page ---- */

void desktop_pass_wipe(Desktop* d) {
    volatile char* p = (volatile char*)d->kb.text;
    for (size_t i = 0; i < sizeof d->kb.text; i++) p[i] = 0;
    dl_kb_reset(&d->kb);
    d->kb_down = -1;
    d->pass_error[0] = '\0';
    d->pass_saved = false;
}

static void draw_shift(PosCanvas* c, DlRect r) {
    const int cx = r.x + r.w / 2;
    const int cy = r.y + r.h / 2;
    frame_triangle(c, (DlRect){ cx - 14, cy - 16, 28, 16 }, true);
    pos_canvas_fill_rect(c, cx - 6, cy, 12, 12, POS_GRAY_BLACK);
}

static void draw_back(PosCanvas* c, DlRect r) {
    const int cx = r.x + r.w / 2;
    const int cy = r.y + r.h / 2;
    pos_canvas_line(c, cx - 15, cy, cx + 15, cy, 3, POS_GRAY_BLACK);
    pos_canvas_line(c, cx - 15, cy, cx - 5, cy - 10, 3, POS_GRAY_BLACK);
    pos_canvas_line(c, cx - 15, cy, cx - 5, cy + 10, 3, POS_GRAY_BLACK);
}

static void draw_key(PosCanvas* c, const DlKbInput* in, const DlKey* k) {
    const DlRect r = k->r;
    const bool off = k->kind == DlKeyConnect && !dl_kb_can_connect(in);
    const bool connect_on = k->kind == DlKeyConnect && !off;
    const uint8_t gray = off ? DL_BUTTON_OFF_GRAY : POS_GRAY_BLACK;
    if (connect_on) {
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, DL_KB_RADIUS, 0, POS_GRAY_BLACK);
    } else {
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, DL_KB_RADIUS, DL_KB_LINE, gray);
    }
    if (k->kind == DlKeyShift) {
        draw_shift(c, r);
        if (in->shift == DlShiftLock) pos_canvas_invert_rect(c, r.x, r.y, r.w, r.h);
        return;
    }
    if (k->kind == DlKeyBack) {
        draw_back(c, r);
        return;
    }
    char label[16];
    dl_kb_label(in, k, label, sizeof label);
    desktop_text_box(c, r, DL_KB_TEXT_SIZE, connect_on ? PosFontBold : PosFontRegular,
                     connect_on ? POS_GRAY_WHITE : gray, PosAlignCenter, label);
}

static void draw_keyboard(PosCanvas* c, const DlKbInput* in) {
    desktop_fill(c, DL_KB_AREA, POS_GRAY_WHITE);
    DlKey keys[DL_KB_MAX_KEYS];
    const int n = dl_kb_layout(in->layout, keys, DL_KB_MAX_KEYS);
    for (int i = 0; i < n; i++) draw_key(c, in, &keys[i]);
}

static void draw_input_box(PosCanvas* c, const DlKbInput* in) {
    const DlRect box = DL_PASS_BOX;
    desktop_fill(c, box, POS_GRAY_WHITE);
    pos_canvas_rect(c, box.x, box.y, box.w, box.h, DL_PASS_BOX_LINE, POS_GRAY_BLACK);
    char text[DL_PASS_MAX * 3 + 1];
    dl_kb_display(in, text, sizeof text);
    const int avail = box.w - 2 * DL_PASS_TEXT_PAD - DL_PASS_CURSOR_W - 4;
    const char* s = text;
    const size_t step = in->hidden ? 3 : 1;
    while (*s != '\0' && pos_text_width(DL_PASS_TEXT_SIZE, PosFontBold, s) > avail) s += step;
    const int x = box.x + DL_PASS_TEXT_PAD;
    const int w = pos_text_draw(c, x, box.y + (box.h - DL_PASS_TEXT_SIZE) / 2, DL_PASS_TEXT_SIZE, PosFontBold,
                                POS_GRAY_BLACK, s);
    pos_canvas_fill_rect(c, x + w + 2, box.y + (box.h - DL_PASS_CURSOR_H) / 2, DL_PASS_CURSOR_W, DL_PASS_CURSOR_H,
                         POS_GRAY_BLACK);
}

static void draw_show_button(PosCanvas* c, const DlKbInput* in) {
    const DlRect b = DL_PASS_SHOW;
    desktop_fill(c, b, POS_GRAY_WHITE);
    frame_button(c, b, in->hidden ? "隐藏" : "显示", true);
}

void desktop_pass_draw(Desktop* d, PosCanvas* c) {
    frame_draw(c, d->pass_open ? "连接网络" : "输入密码", NULL, false, "取消");
    desktop_text_box(c, (DlRect){ DL_MARGIN, DL_PASS_SSID_Y, DL_SCREEN_W - 2 * DL_MARGIN, DL_PASS_SSID_SIZE + 8 },
                     DL_PASS_SSID_SIZE, PosFontRegular, DL_PASS_SSID_GRAY, PosAlignLeft, d->pass_ssid);
    if (d->pass_stage != PassInput) {
        char msg[POS_NET_SSID_MAX + 32];
        snprintf(msg, sizeof msg, "正在连接 %s…", d->pass_ssid);
        frame_message(c, 560, msg, NULL);
        return;
    }
    draw_input_box(c, &d->kb);
    draw_show_button(c, &d->kb);
    if (d->pass_error[0] != '\0') {
        desktop_text_box(c, (DlRect){ DL_MARGIN, DL_PASS_ERROR_Y, DL_SCREEN_W - 2 * DL_MARGIN, DL_PASS_ERROR_SIZE + 8 },
                         DL_PASS_ERROR_SIZE, PosFontRegular, POS_GRAY_BLACK, PosAlignLeft, d->pass_error);
    }
    draw_keyboard(c, &d->kb);
}

static DlRect key_rect(const DlKbInput* in, int index) {
    DlKey keys[DL_KB_MAX_KEYS];
    const int n = dl_kb_layout(in->layout, keys, DL_KB_MAX_KEYS);
    return (index >= 0 && index < n) ? keys[index].r : (DlRect){ 0, 0, 0, 0 };
}

static bool key_enabled(const DlKbInput* in, int index) {
    DlKey keys[DL_KB_MAX_KEYS];
    const int n = dl_kb_layout(in->layout, keys, DL_KB_MAX_KEYS);
    if (index < 0 || index >= n) return false;
    return keys[index].kind != DlKeyConnect || dl_kb_can_connect(in);
}

void desktop_pass_key_down(Desktop* d, int key) {
    if (d->kb_down >= 0 || !key_enabled(&d->kb, key)) return;
    const DlRect r = key_rect(&d->kb, key);
    pos_canvas_invert_rect(pos_gui_desktop_canvas(), r.x, r.y, r.w, r.h);
    d->kb_down = key;
    desktop_present(PosRefreshFast, &r);
}

void desktop_pass_key_up(Desktop* d, int key) {
    PosCanvas* c = pos_gui_desktop_canvas();
    DlRect area = { 0, 0, 0, 0 };
    if (d->kb_down >= 0) {
        area = key_rect(&d->kb, d->kb_down);
        pos_canvas_invert_rect(c, area.x, area.y, area.w, area.h);
        d->kb_down = -1;
    }
    if (key >= 0) {
        const bool could_connect = dl_kb_can_connect(&d->kb);
        const int changed = dl_kb_press(&d->kb, key);
        if ((changed & DlKbConnect) != 0) {
            pass_connect(d);
            desktop_redraw_page(d);
            return;
        }
        if (dl_kb_can_connect(&d->kb) != could_connect) {
            desktop_redraw_page(d);
            return;
        }
        if ((changed & DlKbChangedLayout) != 0) {
            draw_keyboard(c, &d->kb);
            area = desktop_union(area, DL_KB_AREA);
        }
        if ((changed & DlKbChangedText) != 0) {
            draw_input_box(c, &d->kb);
            area = desktop_union(area, DL_PASS_BOX);
        }
    }
    if (area.w > 0) desktop_present(PosRefreshFast, &area);
}

void desktop_pass_toggle_hidden(Desktop* d) {
    PosCanvas* c = pos_gui_desktop_canvas();
    d->kb.hidden = !d->kb.hidden;
    draw_input_box(c, &d->kb);
    draw_show_button(c, &d->kb);
    const DlRect area = desktop_union(DL_PASS_BOX, DL_PASS_SHOW);
    desktop_present(PosRefreshFast, &area);
}

void desktop_pass_cancel(Desktop* d) {
    desktop_pass_wipe(d);
    desktop_show(d, DlViewScan);
}

/* ---- Results ---- */

static const char* connect_error(PosNetResult r) {
    return dl_pass_error((DlNetResult)r);
}

static void synced_text(char* out, size_t size) {
    PosSysStatus st;
    pos_sys_status(&st);
    DlDateTime dt;
    dl_datetime_from_unix(st.unix_sec, &dt);
    char hm[8];
    dl_format_time(hm, sizeof hm, &dt);
    snprintf(out, size, "同步完成 %s", hm);
}

static void connect_finished(Desktop* d, const PosNetStatus* st) {
    char body[96];
    const bool here = d->view == DlViewPass;
    d->pass_stage = PassInput;
    if (st->last_result == PosNetResultOk) {
        snprintf(body, sizeof body, "已连接到 %s", st->ssid);
        if (here) desktop_switch(d, DlViewNet);
        desktop_notice_show(d, "网络设置", body);
    } else if (here && d->pass_saved && st->last_result == PosNetResultAuthFailed) {
        // The stored password no longer works: ask for the new one.
        d->pass_saved = false;
        d->pass_open = false;
        snprintf(d->pass_error, sizeof d->pass_error, "%s", connect_error(st->last_result));
        desktop_redraw_page(d);
    } else if (here && !d->pass_open) {
        snprintf(d->pass_error, sizeof d->pass_error, "%s", connect_error(st->last_result));
        desktop_redraw_page(d);
    } else {
        if (here) desktop_switch(d, DlViewScan);
        desktop_notice_show(d, "无法连接", connect_error(st->last_result));
    }
}

static void sync_finished(Desktop* d, const PosNetStatus* st) {
    char body[96];
    if (st->last_result == PosNetResultOk) {
        if (d->view == DlViewTime) desktop_time_enter(d);
        synced_text(body, sizeof body);
    } else {
        snprintf(body, sizeof body, "同步失败：%s", dl_fmt_net_result((DlNetResult)st->last_result));
    }
    desktop_notice_show(d, "联网同步", body);
}

bool desktop_net_wait_event(Desktop* d) {
    PosNetStatus st;
    pos_net_status(&st);
    switch (d->net_wait) {
    case NetWaitScan:
        if (st.activity == PosNetScanning) return false;
        d->net_wait = NetWaitNone;
        d->ap_count = pos_net_scan_results(d->aps, POS_NET_SCAN_MAX);
        if (d->ap_count < 0) d->ap_count = 0;
        if (d->ap_count > POS_NET_SCAN_MAX) d->ap_count = POS_NET_SCAN_MAX;
        d->scan = ScanDone;
        d->page = d->view == DlViewScan ? 0 : d->page;
        if (d->app_running || d->view != DlViewScan) return false;
        desktop_redraw_page(d);
        return true;
    case NetWaitConnect:
        if (st.activity != PosNetIdle) return false;
        d->net_wait = NetWaitNone;
        if (d->app_running) return false;
        connect_finished(d, &st);
        return true;
    case NetWaitSync:
        if (st.activity != PosNetIdle) return false;
        d->net_wait = NetWaitNone;
        if (d->app_running) return false;
        sync_finished(d, &st);
        return true;
    case NetWaitNone:
    default: return false;
    }
}
