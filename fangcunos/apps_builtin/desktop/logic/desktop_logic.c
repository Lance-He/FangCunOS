/*
 * Desktop pure logic, see desktop_logic.h.
 */
#include "desktop_logic.h"

#include <stdio.h>
#include <string.h>

#include "dl_keyboard.h"

static const DlRect k_zero = { 0, 0, 0, 0 };

/* ---- Boot ---- */

DlRect dl_boot_bar_fill(int stage) {
    if (stage < 1 || stage > DL_BOOT_STAGES) return k_zero;
    const int inner_w = DL_BOOT_BAR_W - 2 * DL_BOOT_BAR_INSET;
    const int inner_h = DL_BOOT_BAR_H - 2 * DL_BOOT_BAR_INSET;
    const int fill_w = (inner_w * stage + DL_BOOT_STAGES / 2) / DL_BOOT_STAGES;
    return (DlRect){ DL_BOOT_BAR_X + DL_BOOT_BAR_INSET, DL_BOOT_BAR_Y + DL_BOOT_BAR_INSET, fill_w, inner_h };
}

/* ---- Status bar ---- */

DlRect dl_bar_wifi(int title_w) {
    if (title_w < 0) title_w = 0;
    return (DlRect){ DL_BAR_SIDE + title_w + DL_BAR_WIFI_GAP, (DL_BAR_H - DL_BAR_WIFI_H) / 2, DL_BAR_WIFI_W,
                     DL_BAR_WIFI_H };
}

DlRect dl_bar_pc(int title_w) {
    const DlRect w = dl_bar_wifi(title_w);
    return (DlRect){ w.x + w.w + DL_BAR_PC_GAP, (DL_BAR_H - DL_BAR_PC_H) / 2, DL_BAR_PC_W, DL_BAR_PC_H };
}

int dl_wifi_arcs(int rssi) {
    if (rssi == 0 || rssi >= -60) return 3;
    if (rssi >= -75) return 2;
    return 1;
}

int dl_battery_fill(int percent, int inner_w) {
    if (inner_w <= 0 || percent <= 0) return 0;
    if (percent >= 100) return inner_w;
    return (percent * inner_w + 50) / 100;
}

DlBarBattery dl_bar_battery(int text_w, bool valid, int percent) {
    if (text_w < 0) text_w = 0;
    DlBarBattery b;
    b.text = (DlRect){ DL_RIGHT - text_w, 0, text_w, DL_BAR_H };
    const int body_x = DL_RIGHT - text_w - DL_BAR_BATT_TEXT_GAP - DL_BAR_BATT_TIP_W - DL_BAR_BATT_W;
    const int body_y = (DL_BAR_H - DL_BAR_BATT_H) / 2;
    b.body = (DlRect){ body_x, body_y, DL_BAR_BATT_W, DL_BAR_BATT_H };
    b.tip = (DlRect){ body_x + DL_BAR_BATT_W, body_y + (DL_BAR_BATT_H - DL_BAR_BATT_TIP_H) / 2, DL_BAR_BATT_TIP_W,
                      DL_BAR_BATT_TIP_H };
    const int inset = DL_BAR_BATT_LINE + DL_BAR_BATT_GAP;
    const int inner_w = DL_BAR_BATT_W - 2 * inset;
    b.fill = (DlRect){ body_x + inset, body_y + inset, valid ? dl_battery_fill(percent, inner_w) : 0,
                       DL_BAR_BATT_H - 2 * inset };
    return b;
}

void dl_bar_battery_text(char* out, size_t size, bool valid, int percent, bool charging) {
    if (!valid) {
        snprintf(out, size, "—%%");
        return;
    }
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    snprintf(out, size, "%d%%%s", percent, charging ? "+" : "");
}

/* ---- Home tiles and icons ---- */

DlRect dl_tile_rect(int i) {
    if (i < 0 || i >= DL_TILES) return k_zero;
    return (DlRect){ DL_MARGIN + i * (DL_TILE_W + DL_TILE_GAP), DL_TILE_Y, DL_TILE_W, DL_TILE_H };
}

DlRect dl_tile_icon(int i) {
    const DlRect t = dl_tile_rect(i);
    if (t.w == 0) return t;
    return (DlRect){ t.x + (t.w - DL_TILE_ICON) / 2, t.y + DL_TILE_ICON_DY, DL_TILE_ICON, DL_TILE_ICON };
}

static DlRect tile_text_box(int i, int dy, int size) {
    const DlRect t = dl_tile_rect(i);
    if (t.w == 0) return t;
    return (DlRect){ t.x + DL_TILE_TEXT_PAD, t.y + dy, t.w - 2 * DL_TILE_TEXT_PAD, size };
}

DlRect dl_tile_value_box(int i) { return tile_text_box(i, DL_TILE_VALUE_DY, DL_TILE_VALUE_SIZE); }
DlRect dl_tile_label_box(int i) { return tile_text_box(i, DL_TILE_LABEL_DY, DL_TILE_LABEL_SIZE); }

DlSignalIcon dl_signal_icon(DlRect area, bool small) {
    static const int k_big_h[4] = { 14, 24, 34, 44 };
    static const int k_small_h[4] = { 9, 15, 21, 27 };
    const int w = small ? 5 : 8;
    const int gap = small ? 3 : 5;
    const int* h = small ? k_small_h : k_big_h;
    const int total = 4 * w + 3 * gap;
    const int x0 = area.x + (area.w - total) / 2;
    const int bottom = area.y + (area.h + h[3]) / 2;
    DlSignalIcon s;
    for (int i = 0; i < 4; i++) s.bars[i] = (DlRect){ x0 + i * (w + gap), bottom - h[i], w, h[i] };
    return s;
}

DlSdIcon dl_sd_icon(DlRect area) {
    enum { W = 42, H = 51, CUT = 13, FINGER_W = 3, FINGER_H = 10, FINGER_X = 6, FINGER_STEP = 6, FINGER_Y = 8 };
    DlSdIcon s;
    s.box = (DlRect){ area.x + (area.w - W) / 2, area.y + (area.h - H) / 2, W, H };
    const int half = DL_ICON_LINE / 2;
    const int l = s.box.x + half;
    const int t = s.box.y + half;
    const int r = s.box.x + W - half;
    const int b = s.box.y + H - half;
    const int cut_x = s.box.x + W - CUT;
    const int cut_y = s.box.y + CUT;
    s.edges[0] = (DlLine){ l, t, cut_x, t };
    s.edges[1] = (DlLine){ cut_x, t, r, cut_y };
    s.edges[2] = (DlLine){ r, cut_y, r, b };
    s.edges[3] = (DlLine){ r, b, l, b };
    s.edges[4] = (DlLine){ l, b, l, t };
    for (int i = 0; i < 4; i++) {
        s.fingers[i] = (DlRect){ s.box.x + FINGER_X + i * FINGER_STEP, s.box.y + FINGER_Y, FINGER_W, FINGER_H };
    }
    s.slash = (DlLine){ area.x + 2, area.y + area.h - 2, area.x + area.w - 2, area.y + 2 };
    return s;
}

DlRect dl_apps_icon_cell(DlRect area, int i) {
    enum { CELL = 22, STEP = 30, TOTAL = 52 };
    if (i < 0 || i >= 4) return k_zero;
    const int ox = area.x + (area.w - TOTAL) / 2;
    const int oy = area.y + (area.h - TOTAL) / 2;
    return (DlRect){ ox + (i % 2) * STEP, oy + (i / 2) * STEP, CELL, CELL };
}

/* ---- Frame, system tabs, settings, lock options ---- */

DlRect dl_title_box(bool button2) {
    const DlRect first = button2 ? DL_BUTTON2 : DL_CLOSE_BUTTON;
    return (DlRect){ DL_MARGIN, first.y, first.x - 16 - DL_MARGIN, first.h };
}

DlRect dl_info_row(int i) {
    if (i < 0 || i >= DL_INFO_ROWS) return k_zero;
    return (DlRect){ DL_MARGIN, DL_CONTENT_Y0 + i * DL_INFO_ROW_H, DL_SCREEN_W - 2 * DL_MARGIN, DL_INFO_ROW_H };
}

DlRect dl_sys_tab(int tab) {
    if (tab < 0 || tab >= DL_SYS_TABS) return k_zero;
    return (DlRect){ DL_MARGIN + tab * DL_SYS_TAB_W, DL_SYS_TAB_Y, DL_SYS_TAB_W, DL_SYS_TAB_H };
}

DlRect dl_sys_info_row(int i) {
    if (i < 0 || i >= DL_INFO_ROWS) return k_zero;
    return (DlRect){ DL_MARGIN, DL_SYS_CONTENT_Y0 + i * DL_INFO_ROW_H, DL_SCREEN_W - 2 * DL_MARGIN, DL_INFO_ROW_H };
}

DlRect dl_settings_row(int slot) {
    if (slot < 0 || slot >= DL_SETTINGS_ROWS) return k_zero;
    return (DlRect){ 0, DL_SET_ROW_Y0 + slot * DL_SET_ROW_H, DL_SCREEN_W, DL_SET_ROW_H };
}

DlRect dl_settings_row_icon(int slot) {
    const DlRect row = dl_settings_row(slot);
    if (row.h == 0) return row;
    return (DlRect){ DL_MARGIN, row.y + (DL_SET_ROW_H - DL_SET_ICON) / 2, DL_SET_ICON, DL_SET_ICON };
}

static const char* const k_top_titles[DL_SETTINGS_TOP] = {
    "系统信息", "网络与连接", "时间", "锁屏与睡眠", "声音", "显示",
};

// Rows of each entry; Sys and Sound open their page directly (one item, no group page).
static const int k_group_items[DL_SETTINGS_TOP][DL_SETTINGS_ROWS] = {
    [DlTopSys] = { DlSetSys, -1, -1, -1, -1, -1 },
    [DlTopNet] = { DlSetNet, DlSetWifiAuto, DlSetLink, -1, -1, -1 },
    [DlTopTime] = { DlSetTime, DlSetNtpAuto, -1, -1, -1, -1 },
    [DlTopLock] = { DlSetLock, DlSetSleepAfter, DlSetSleep, DlSetPickup, DlSetAutoOff, -1 },
    [DlTopSound] = { DlSetSound, -1, -1, -1, -1, -1 },
    [DlTopDisplay] = { DlSetPageStyle, DlSetClearEvery, -1, -1, -1, -1 },
};

const char* dl_settings_top_title(int top) {
    if (top < 0 || top >= DL_SETTINGS_TOP) return "";
    return k_top_titles[top];
}

bool dl_settings_top_is_group(int top) {
    return top == DlTopNet || top == DlTopTime || top == DlTopLock || top == DlTopDisplay;
}

int dl_settings_group_rows(int top) {
    if (!dl_settings_top_is_group(top)) return 0;
    int n = 0;
    while (n < DL_SETTINGS_ROWS && k_group_items[top][n] >= 0) n++;
    return n;
}

int dl_settings_group_item(int top, int slot) {
    if (top < 0 || top >= DL_SETTINGS_TOP || slot < 0 || slot >= DL_SETTINGS_ROWS) return -1;
    return k_group_items[top][slot];
}

int dl_settings_item_top(int item, int* slot) {
    for (int t = 0; t < DL_SETTINGS_TOP; t++) {
        for (int s = 0; s < DL_SETTINGS_ROWS; s++) {
            if (k_group_items[t][s] == item && item >= 0) {
                if (slot != NULL) *slot = s;
                return t;
            }
        }
    }
    if (slot != NULL) *slot = 0;
    return -1;
}

void dl_display_group_summary(char* out, size_t size, uint32_t page_style, uint32_t clear_every) {
    if (out == NULL || size == 0) return;
    const char* page = dl_option_label(DlSetPageStyle, page_style);
    if (page == NULL) page = "16 级灰度";
    if (clear_every == 0u) {
        snprintf(out, size, "%s · 不自动清残影", page);
    } else {
        snprintf(out, size, "%s · 每 %u 次换页清残影", page, (unsigned)clear_every);
    }
}

void dl_lock_group_summary(char* out, size_t size, uint32_t lock_sec, uint32_t sleep_after_sec) {
    if (out == NULL || size == 0) return;
    const char* sleep = dl_option_label(DlSetSleepAfter, sleep_after_sec);
    char sleep_text[32];
    if (sleep == NULL) {
        snprintf(sleep_text, sizeof sleep_text, "%u 秒后睡眠", (unsigned)sleep_after_sec);
    } else {
        snprintf(sleep_text, sizeof sleep_text, "%s睡眠", sleep);   // "5 分钟睡眠", "锁屏后立即睡眠"
    }
    const char* lock = dl_lock_option_label(lock_sec);
    // "1 分钟锁屏"; the never option's label already says "永不锁屏".
    snprintf(out, size, "%s%s · %s", lock, strstr(lock, "锁屏") != NULL ? "" : "锁屏", sleep_text);
}

static const char* const k_settings_titles[DL_SETTINGS_TITLES] = {
    "系统状态", "Wi-Fi", "自动锁屏", "自动睡眠", "时间设置", "睡眠方式", "拿起唤醒", "自动关机",
    "Wi-Fi 自动连接", "自动对时", "声音", "电脑连接", "开机音乐", "关机音乐", "换页画质", "清除残影",
};

const char* dl_settings_title(int item) {
    if (item < 0 || item >= DL_SETTINGS_TITLES) return "";
    return k_settings_titles[item];
}

bool dl_settings_is_option(int item) {
    return item == DlSetSleepAfter || (item >= DlSetSleep && item <= DlSetNtpAuto) || item == DlSetBootTune ||
           item == DlSetOffTune || item == DlSetPageStyle || item == DlSetClearEvery;
}

const char* dl_option_hint(int item, bool light_tier) {
    switch (item) {
    case DlSetSleepAfter: return "锁屏后保持联网，到时才睡眠并断开网络";
    case DlSetSleep: return "自动睡眠时用哪种方式省电";
    case DlSetPickup: return "浅睡时拿起设备会唤醒联网，不会解锁";
    case DlSetAutoOff: return light_tier ? "浅睡超过设定时间后自动关机" : "仅浅睡时有效，当前睡眠方式不是浅睡";
    case DlSetWifiAuto: return "开机和唤醒后自动连接已保存的网络";
    case DlSetNtpAuto: return "连上网络后自动对时，之后每 6 小时一次";
    case DlSetBootTune:
    case DlSetOffTune: return "点一下选项即可试听";
    case DlSetPageStyle: return "换页时用哪种刷新，桌面和应用都按这里来";
    case DlSetClearEvery: return "整屏闪一下黑白，把累积的残影清掉";
    default: return "";
    }
}

const char* dl_option_label(int item, uint32_t value) {
    switch (item) {
    case DlSetSleep:
        if (value == 0u) return "浅睡";
        if (value == 1u) return "软睡";
        if (value == 2u) return "关机";
        return NULL;
    case DlSetPickup:
    case DlSetWifiAuto:
    case DlSetNtpAuto:
        if (value == 1u) return "开";
        if (value == 0u) return "关";
        return NULL;
    case DlSetSleepAfter:
        switch (value) {
        case 0u: return "锁屏后立即";
        case 60u: return "1 分钟";
        case 300u: return "5 分钟";
        case 600u: return "10 分钟";
        case 1800u: return "30 分钟";
        default: return NULL;
        }
    case DlSetAutoOff:
        switch (value) {
        case 0u: return "从不";
        case 30u: return "30 分钟";
        case 60u: return "1 小时";
        case 120u: return "2 小时";
        case 240u: return "4 小时";
        default: return NULL;
        }
    case DlSetBootTune:
    case DlSetOffTune: {
        static const char* const k_tunes[] = { "无", "原创", "欢乐颂", "致爱丽丝", "大华尔兹" };
        return value < sizeof k_tunes / sizeof k_tunes[0] ? k_tunes[value] : NULL;
    }
    case DlSetPageStyle:
        if (value == 0u) return "16 级灰度";
        if (value == 1u) return "8 级灰度";
        if (value == 2u) return "黑白";
        return NULL;
    case DlSetClearEvery:
        switch (value) {
        case 0u: return "从不";
        case 7u: return "每 7 次换页";
        case 14u: return "每 14 次换页";
        case 30u: return "每 30 次换页";
        default: return NULL;
        }
    default: return NULL;
    }
}

const char* dl_option_desc(int item, uint32_t value) {
    if (item == DlSetPageStyle) {
        if (value == 0u) return "画质最好，换页最慢（默认）";
        if (value == 1u) return "灰阶少一半，换页更快";
        if (value == 2u) return "只有黑白，换页最快，残影最多";
        return NULL;
    }
    if (item == DlSetClearEvery) {
        if (value == 7u) return "残影最少，闪屏最多";
        if (value == 14u) return "默认";
        if (value == 30u) return "闪屏更少，残影会多一些";
        if (value == 0u) return "不再自动闪屏，残影越积越多";
        return NULL;
    }
    if (item != DlSetSleep) return NULL;
    if (value == 0u) return "耗电少，按电源键立即回到原来的界面";
    if (value == 1u) return "更省电，短按电源键重新开机";
    if (value == 2u) return "最省电，长按电源键开机";
    return NULL;
}

void dl_option_summary(char* out, size_t size, int item, uint32_t value, bool imu_ok, bool light_tier) {
    if (out == NULL || size == 0) return;
    if (item == DlSetPickup && !imu_ok) {
        snprintf(out, size, "%s", "不可用");
        return;
    }
    if (item == DlSetAutoOff && !light_tier) {
        snprintf(out, size, "%s", "仅浅睡时有效");
        return;
    }
    const char* label = dl_option_label(item, value);
    if (label != NULL) {
        snprintf(out, size, "%s", label);
    } else {
        snprintf(out, size, "%u", (unsigned)value);
    }
}

DlRect dl_switch_rect(DlRect row) {
    return (DlRect){ DL_RIGHT - DL_SWITCH_W, row.y + (row.h - DL_SWITCH_H) / 2, DL_SWITCH_W, DL_SWITCH_H };
}

DlRect dl_net_saved_row(int i) {
    if (i < 0 || i >= DL_NET_SAVED_ROWS) return k_zero;
    return (DlRect){ 0, DL_NET_SAVED_ROW_Y0 + i * DL_NET_SAVED_ROW_H, DL_SCREEN_W, DL_NET_SAVED_ROW_H };
}

DlRect dl_net_forget_button(int i) {
    const DlRect row = dl_net_saved_row(i);
    if (row.h == 0) return row;
    return (DlRect){ DL_RIGHT - DL_NET_FORGET_W, row.y + (row.h - DL_NET_FORGET_H) / 2, DL_NET_FORGET_W,
                     DL_NET_FORGET_H };
}

DlRect dl_lock_row(int slot) {
    if (slot < 0 || slot >= DL_LOCK_OPTIONS) return k_zero;
    return (DlRect){ 0, DL_LOCK_ROW_Y0 + slot * DL_LOCK_ROW_H, DL_SCREEN_W, DL_LOCK_ROW_H };
}

static const uint32_t k_lock_secs[DL_LOCK_OPTIONS] = { 30u, 60u, 180u, 300u, 600u, 0u };
static const char* const k_lock_labels[DL_LOCK_OPTIONS] = {
    "30 秒", "1 分钟", "3 分钟", "5 分钟", "10 分钟", "永不锁屏",
};

uint32_t dl_lock_option_sec(int index) {
    if (index < 0 || index >= DL_LOCK_OPTIONS) return 300u;
    return k_lock_secs[index];
}

int dl_lock_option_index(uint32_t sec) {
    for (int i = 0; i < DL_LOCK_OPTIONS; i++) {
        if (k_lock_secs[i] == sec) return i;
    }
    return 3;
}

const char* dl_lock_option_label(uint32_t sec) {
    return k_lock_labels[dl_lock_option_index(sec)];
}

DlRect dl_big_button(DlView view, int i) {
    switch (view) {
    case DlViewCard:
        if (i == 0) return (DlRect){ DL_MARGIN, DL_CARD_SPEED_Y, DL_BIG_W, DL_BIG_H };
        break;
    case DlViewNet:
        if (i == 0 || i == 1) {
            return (DlRect){ DL_MARGIN + i * (DL_BIG_W - DL_NET_BUTTON_W), DL_NET_BUTTON_Y, DL_NET_BUTTON_W,
                             DL_NET_BUTTON_H };
        }
        if (i == 2) return DL_NET_AUTO_ROW;
        break;
    case DlViewTime:
        if (i == 0) return (DlRect){ DL_MARGIN, DL_TIME_SAVE_Y, DL_BIG_W, DL_BIG_H };
        if (i == 1) return (DlRect){ DL_MARGIN, DL_TIME_NTP_Y, DL_BIG_W, DL_BIG_H };
        break;
    case DlViewLink:
        if (i == 0) return (DlRect){ DL_MARGIN, DL_LINK_UNPAIR_Y, DL_BIG_W, DL_BIG_H };
        break;
    default: break;
    }
    return k_zero;
}

DlRect dl_menu_row(int slot) {
    if (slot < 0 || slot >= DL_ROWS_PER_PAGE) return k_zero;
    return (DlRect){ 0, DL_ROW_Y0 + slot * DL_ROW_H, DL_SCREEN_W, DL_ROW_H };
}

DlRect dl_menu_row_icon(int slot) {
    const DlRect row = dl_menu_row(slot);
    if (row.h == 0) return row;
    return (DlRect){ DL_MARGIN, row.y + (DL_ROW_H - DL_ROW_ICON) / 2, DL_ROW_ICON, DL_ROW_ICON };
}

DlRect dl_scan_row_signal(int slot) {
    const DlRect row = dl_menu_row(slot);
    if (row.h == 0) return row;
    return (DlRect){ DL_RIGHT - DL_ROW_SIGNAL, row.y + (DL_ROW_H - DL_ROW_SIGNAL) / 2, DL_ROW_SIGNAL, DL_ROW_SIGNAL };
}

DlDefaultIcon dl_default_icon(DlRect area) {
    enum { OUTER_INSET = 8, OUTER = 80, WIN_X = 22, WIN_Y = 30, WIN_W = 52, WIN_H = 40, TITLE_H = 10,
           LINE_X = 8, LINE_DY = 8, LINE_STEP = 10, LINE_H = DL_DEFAULT_ICON_LINE };
    DlDefaultIcon d;
    d.outer = (DlRect){ area.x + OUTER_INSET, area.y + OUTER_INSET, OUTER, OUTER };
    d.window = (DlRect){ area.x + WIN_X, area.y + WIN_Y, WIN_W, WIN_H };
    d.title = (DlRect){ d.window.x, d.window.y, WIN_W, TITLE_H };
    const int line_x = d.window.x + LINE_X;
    const int line_y = d.title.y + TITLE_H + LINE_DY;
    d.lines[0] = (DlRect){ line_x, line_y, 32, LINE_H };
    d.lines[1] = (DlRect){ line_x, line_y + LINE_STEP, 22, LINE_H };
    return d;
}

/* ---- Time page ---- */

static DlRect time_col(int col, int y, int h) {
    if (col < 0 || col >= DL_TCOLS) return k_zero;
    return (DlRect){ DL_TCOL_X0 + col * DL_TCOL_STEP, y, DL_TCOL_W, h };
}

DlRect dl_time_up(int col) { return time_col(col, DL_TUP_Y, DL_TARROW_H); }
DlRect dl_time_num(int col) { return time_col(col, DL_TNUM_Y, DL_TNUM_H); }
DlRect dl_time_down(int col) { return time_col(col, DL_TDOWN_Y, DL_TARROW_H); }
DlRect dl_time_label(int col) { return time_col(col, DL_TLABEL_Y, DL_TLABEL_SIZE); }

/* ---- Hit testing ---- */

bool dl_rect_contains(DlRect r, int x, int y) {
    return r.w > 0 && r.h > 0 && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static DlHit hit(DlHitKind kind, int index) {
    return (DlHit){ kind, index };
}

static DlHit hit_notice(const DlHitState* st, int x, int y) {
    if (st->notice_cancel) {
        if (dl_rect_contains(DL_NOTICE_CANCEL, x, y)) return hit(DlHitNoticeCancel, 0);
        if (dl_rect_contains(DL_NOTICE_OK2, x, y)) return hit(DlHitNoticeOk, 0);
        return hit(DlHitNone, 0);
    }
    return dl_rect_contains(DL_NOTICE_OK, x, y) ? hit(DlHitNoticeOk, 0) : hit(DlHitNone, 0);
}

static DlHit hit_link(const DlHitState* st, int x, int y) {
    if (st->link_prompt == DlLinkPromptOta) {
        if (dl_rect_contains(DL_LINK_NO, x, y)) return hit(DlHitLinkCancel, 0);
        if (dl_rect_contains(DL_LINK_YES, x, y)) return hit(DlHitLinkAccept, 0);
        return hit(DlHitNone, 0);
    }
    return dl_rect_contains(DL_LINK_CANCEL, x, y) ? hit(DlHitLinkCancel, 0) : hit(DlHitNone, 0);
}

static DlHit hit_home(int x, int y) {
    for (int i = 0; i < DL_TILES; i++) {
        if (dl_rect_contains(dl_tile_rect(i), x, y)) return hit(DlHitTile, i);
    }
    return hit(DlHitNone, 0);
}

static DlHit hit_content(const DlHitState* st, int x, int y) {
    switch (st->view) {
    case DlViewMenu:
    case DlViewScan:
        for (int i = 0; i < st->rows_on_page && i < DL_ROWS_PER_PAGE; i++) {
            if (dl_rect_contains(dl_menu_row(i), x, y)) return hit(DlHitRow, i);
        }
        break;
    case DlViewNet:
        // Saved networks: only their "忘记" buttons react.
        for (int i = 0; i < st->rows_on_page && i < DL_NET_SAVED_ROWS; i++) {
            if (dl_rect_contains(dl_net_forget_button(i), x, y)) return hit(DlHitRow, i);
        }
        break;
    case DlViewSettings:
    case DlViewSound:
    case DlViewLink:
        for (int i = 0; i < st->rows_on_page && i < DL_SETTINGS_ROWS; i++) {
            if (dl_rect_contains(dl_settings_row(i), x, y)) return hit(DlHitRow, i);
        }
        break;
    case DlViewLock:
    case DlViewOption:
        for (int i = 0; i < st->rows_on_page && i < DL_LOCK_OPTIONS; i++) {
            if (dl_rect_contains(dl_lock_row(i), x, y)) return hit(DlHitRow, i);
        }
        break;
    case DlViewSys:
        for (int t = 0; t < DL_SYS_TABS; t++) {
            if (dl_rect_contains(dl_sys_tab(t), x, y)) return hit(DlHitTab, t);
        }
        break;
    case DlViewTime:
        for (int c = 0; c < DL_TCOLS; c++) {
            if (dl_rect_contains(dl_time_up(c), x, y)) return hit(DlHitTimeUp, c);
            if (dl_rect_contains(dl_time_down(c), x, y)) return hit(DlHitTimeDown, c);
        }
        break;
    case DlViewPass:
        if (!st->keyboard) break;
        if (dl_rect_contains(DL_PASS_SHOW, x, y)) return hit(DlHitShowHide, 0);
        {
            const int k = dl_kb_hit((DlKbLayout)st->kb_layout, x, y);
            if (k >= 0) return hit(DlHitKey, k);
        }
        break;
    default: break;
    }
    for (int i = 0; i < 8; i++) {
        if ((st->big_mask & (1u << i)) != 0 && dl_rect_contains(dl_big_button(st->view, i), x, y)) {
            return hit(DlHitBig, i);
        }
    }
    return hit(DlHitNone, 0);
}

DlHit dl_hit_test(const DlHitState* st, int x, int y) {
    if (st == NULL || x < 0 || x >= DL_SCREEN_W || y < 0 || y >= DL_SCREEN_H) return hit(DlHitNone, 0);
    if (st->link_prompt != DlLinkPromptNone) return hit_link(st, x, y);
    if (st->notice_open) return hit_notice(st, x, y);
    if (st->view == DlViewHome) return hit_home(x, y);
    if (y < DL_BAR_H + DL_BAR_LINE) {
        return x < DL_BAR_HOME_TAP_W ? hit(DlHitStatusBar, 0) : hit(DlHitNone, 0);
    }
    if (dl_rect_contains(DL_CLOSE_BUTTON, x, y)) return hit(DlHitClose, 0);
    if (st->button2 && dl_rect_contains(DL_BUTTON2, x, y)) return hit(DlHitButton2, 0);
    if (st->has_prev && dl_rect_contains(DL_PREV_BUTTON, x, y)) return hit(DlHitPrev, 0);
    if (st->has_next && dl_rect_contains(DL_NEXT_BUTTON, x, y)) return hit(DlHitNext, 0);
    return hit_content(st, x, y);
}

bool dl_hit_equal(DlHit a, DlHit b) {
    return a.kind == b.kind && a.index == b.index;
}

bool dl_hit_has_feedback(DlHit h) {
    return h.kind == DlHitTile || h.kind == DlHitBig || h.kind == DlHitButton2;
}

void dl_press_reset(DlPress* press) {
    press->down = false;
    press->hit = hit(DlHitNone, 0);
}

void dl_press_down(DlPress* press, DlHit h) {
    press->down = true;
    press->hit = h;
}

bool dl_press_up(DlPress* press, DlHit h, DlHit* out) {
    const bool was_down = press->down;
    const DlHit first = press->hit;
    dl_press_reset(press);
    if (!was_down || first.kind == DlHitNone || !dl_hit_equal(first, h)) return false;
    if (out != NULL) *out = first;
    return true;
}

/* ---- Paging ---- */

int dl_page_count(int count) {
    if (count <= 0) return 1;
    return (count + DL_ROWS_PER_PAGE - 1) / DL_ROWS_PER_PAGE;
}

int dl_page_clamp(int page, int count) {
    const int n = dl_page_count(count);
    if (page < 0) return 0;
    if (page >= n) return n - 1;
    return page;
}

int dl_page_first(int page) {
    return (page < 0 ? 0 : page) * DL_ROWS_PER_PAGE;
}

int dl_page_rows(int page, int count) {
    if (count <= 0 || page < 0) return 0;
    const int left = count - dl_page_first(page);
    if (left <= 0) return 0;
    return left < DL_ROWS_PER_PAGE ? left : DL_ROWS_PER_PAGE;
}

bool dl_page_has_prev(int page, int count) { return dl_page_clamp(page, count) > 0; }
bool dl_page_has_next(int page, int count) { return dl_page_clamp(page, count) < dl_page_count(count) - 1; }

void dl_format_page(char* out, size_t size, int page, int count) {
    snprintf(out, size, "%d / %d", dl_page_clamp(page, count) + 1, dl_page_count(count));
}

void dl_format_pages(char* out, size_t size, int page, int pages) {
    if (pages < 1) pages = 1;
    if (page < 0) page = 0;
    if (page >= pages) page = pages - 1;
    snprintf(out, size, "%d / %d", page + 1, pages);
}

/* ---- Date and time ---- */

void dl_datetime_from_unix(uint32_t unix_sec, DlDateTime* out) {
    const uint32_t days = unix_sec / 86400u;
    const uint32_t secs = unix_sec % 86400u;
    out->hour = (int)(secs / 3600u);
    out->minute = (int)(secs / 60u % 60u);
    out->weekday = (int)((days + 4u) % 7u);

    const uint32_t z = days + 719468u;
    const uint32_t era = z / 146097u;
    const uint32_t doe = z - era * 146097u;
    const uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    const uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const uint32_t mp = (5u * doy + 2u) / 153u;
    const uint32_t d = doy - (153u * mp + 2u) / 5u + 1u;
    const uint32_t m = mp < 10u ? mp + 3u : mp - 9u;
    out->year = (int)(yoe + era * 400u + (m <= 2u ? 1u : 0u));
    out->month = (int)m;
    out->day = (int)d;
}

void dl_format_time(char* out, size_t size, const DlDateTime* dt) {
    snprintf(out, size, "%02d:%02d", dt->hour % 24, dt->minute % 60);
}

void dl_format_date(char* out, size_t size, const DlDateTime* dt) {
    static const char* const k_week[7] = { "日", "一", "二", "三", "四", "五", "六" };
    const int wd = dt->weekday >= 0 && dt->weekday < 7 ? dt->weekday : 0;
    snprintf(out, size, "%d月%d日 星期%s", dt->month, dt->day, k_week[wd]);
}

/* ---- Tile texts ---- */

DlCardState dl_card_state(bool present, bool mounted, bool needs_format) {
    if (mounted) return DlCardOk;
    if (!present) return DlCardNone;
    if (needs_format) return DlCardBadFormat;
    return DlCardError;
}

void dl_format_free(char* out, size_t size, uint64_t free_bytes) {
    const uint64_t mib = 1ull << 20;
    const uint64_t gib = 1ull << 30;
    const uint64_t mb = (free_bytes + mib / 2u) / mib;
    if (mb < 1024u) {
        snprintf(out, size, "%llu MB", (unsigned long long)mb);
        return;
    }
    const uint64_t tenths = (free_bytes * 10u + gib / 2u) / gib;
    snprintf(out, size, "%llu.%llu GB", (unsigned long long)(tenths / 10u), (unsigned long long)(tenths % 10u));
}

static void tile_set(DlTileText* out, const char* value, const char* label) {
    snprintf(out->value, sizeof out->value, "%s", value);
    snprintf(out->label, sizeof out->label, "%s", label);
    out->slash = false;
}

void dl_tile_settings(DlTileText* out, bool healthy) {
    tile_set(out, "设置", healthy ? "系统正常" : "系统异常");
}

void dl_tile_net(DlTileText* out, bool available, bool connected) {
    const char* value = "未连接";
    if (!available) value = "不可用";
    else if (connected) value = "已连接";
    tile_set(out, value, "网络");
}

void dl_tile_tf(DlTileText* out, DlCardState state, uint64_t free_bytes) {
    switch (state) {
    case DlCardOk: {
        char value[24];
        dl_format_free(value, sizeof value, free_bytes);
        tile_set(out, value, "TF 卡");
        break;
    }
    case DlCardBadFormat: tile_set(out, "格式不符", "TF 卡"); break;
    case DlCardError: tile_set(out, "无法读取", "TF 卡"); break;
    case DlCardNone:
    default:
        tile_set(out, "无卡", "TF 卡");
        out->slash = true;
        break;
    }
}

void dl_tile_apps(DlTileText* out, bool mounted, int runnable) {
    if (!mounted) {
        tile_set(out, "—", "应用");
        return;
    }
    char value[12];
    snprintf(value, sizeof value, "%d", runnable < 0 ? 0 : runnable);
    tile_set(out, value, "应用");
}

void dl_format_menu_title(char* out, size_t size, int count) {
    snprintf(out, size, "应用 (%d)", count < 0 ? 0 : count);
}

/* ---- M4 "电脑连接" page ---- */

void dl_link_address(char* out, size_t size, bool enabled, bool running, bool wifi_connected, const char* ip,
                     unsigned port) {
    if (size == 0) return;
    if (!enabled) {
        snprintf(out, size, "未开启");
    } else if (!wifi_connected) {
        snprintf(out, size, "未连接 Wi-Fi");
    } else if (!running || ip == NULL || ip[0] == '\0') {
        snprintf(out, size, "正在启动");
    } else {
        snprintf(out, size, "%s:%u", ip, port);
    }
}

void dl_link_paired(char* out, size_t size, int count) {
    if (size == 0) return;
    if (count <= 0) {
        snprintf(out, size, "没有");
    } else {
        snprintf(out, size, "%d 台", count);
    }
}
