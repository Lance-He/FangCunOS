/*
 * Settings menu (one page of 5 groups; 网络与连接 / 时间 / 锁屏与睡眠 open a group page
 * with the same row style: vector icons, summaries, chevrons), the lock
 * screen timeout page, the radio-list pages (M4 自动睡眠; M3 睡眠方式, 拿起唤醒, 自动关机,
 * Wi-Fi 自动连接, 自动对时, 开机音乐, 关机音乐) and the M3.4 sound page, all backed
 * by the settings service (pos_setting_*).
 */
#include <stdio.h>
#include <string.h>

#include "desktop_internal.h"
#include "pos_link.h"
#include "pos_log.h"

#define SAVE_FAILED_TEXT "保存失败，重启后可能恢复原值"

/* ---- Settings icons (56 x 56 framed) ---- */

static void draw_mini_chip(PosCanvas* c, DlRect r) {
    const int cx = r.x + r.w / 2;
    const int cy = r.y + r.h / 2;
    pos_canvas_rect(c, cx - 10, cy - 10, 20, 20, 3, POS_GRAY_BLACK);
    pos_canvas_fill_rect(c, cx - 3, cy - 3, 6, 6, POS_GRAY_BLACK);
    for (int i = -5; i <= 5; i += 5) {
        pos_canvas_fill_rect(c, cx + i - 1, cy - 15, 2, 5, POS_GRAY_BLACK);
        pos_canvas_fill_rect(c, cx + i - 1, cy + 10, 2, 5, POS_GRAY_BLACK);
        pos_canvas_fill_rect(c, cx - 15, cy + i - 1, 5, 2, POS_GRAY_BLACK);
        pos_canvas_fill_rect(c, cx + 10, cy + i - 1, 5, 2, POS_GRAY_BLACK);
    }
}

static void draw_mini_lock(PosCanvas* c, DlRect r) {
    const int cx = r.x + r.w / 2;
    const int cy = r.y + r.h / 2 + 2;
    pos_canvas_circle(c, cx, cy - 10, 8, 3, POS_GRAY_BLACK);
    pos_canvas_fill_rect(c, cx - 13, cy - 5, 26, 21, POS_GRAY_WHITE);
    pos_canvas_round_rect(c, cx - 13, cy - 5, 26, 21, 5, 3, POS_GRAY_BLACK);
    pos_canvas_circle(c, cx, cy + 5, 3, 0, POS_GRAY_BLACK);
}

static void draw_mini_clock(PosCanvas* c, DlRect r) {
    const int cx = r.x + r.w / 2;
    const int cy = r.y + r.h / 2;
    pos_canvas_circle(c, cx, cy, 16, 3, POS_GRAY_BLACK);
    pos_canvas_line(c, cx, cy, cx, cy - 9, 3, POS_GRAY_BLACK);
    pos_canvas_line(c, cx, cy, cx + 7, cy + 4, 3, POS_GRAY_BLACK);
}

static void draw_mini_moon(PosCanvas* c, DlRect r) {
    const int cx = r.x + r.w / 2;
    const int cy = r.y + r.h / 2;
    pos_canvas_circle(c, cx, cy, 15, 0, POS_GRAY_BLACK);
    pos_canvas_circle(c, cx + 8, cy - 6, 13, 0, POS_GRAY_WHITE);
}

static void draw_mini_sleep_after(PosCanvas* c, DlRect r) {
    // A moon with a small clock badge: sleep some time after the lock.
    draw_mini_moon(c, (DlRect){ r.x - 4, r.y - 4, r.w, r.h });
    const int bx = r.x + r.w - 14, by = r.y + r.h - 14;
    pos_canvas_circle(c, bx, by, 11, 0, POS_GRAY_WHITE);
    pos_canvas_circle(c, bx, by, 9, 2, POS_GRAY_BLACK);
    pos_canvas_line(c, bx, by, bx, by - 5, 2, POS_GRAY_BLACK);
    pos_canvas_line(c, bx, by, bx + 4, by + 2, 2, POS_GRAY_BLACK);
}

static void draw_mini_pickup(PosCanvas* c, DlRect r) {
    const int cx = r.x + r.w / 2;
    const int cy = r.y + r.h / 2;
    pos_canvas_round_rect(c, cx - 9, cy - 15, 18, 30, 4, 3, POS_GRAY_BLACK);
    pos_canvas_line(c, cx - 17, cy - 8, cx - 17, cy + 8, 3, POS_GRAY_BLACK);
    pos_canvas_line(c, cx + 16, cy - 8, cx + 16, cy + 8, 3, POS_GRAY_BLACK);
}

static void draw_mini_power(PosCanvas* c, DlRect r) {
    const int cx = r.x + r.w / 2;
    const int cy = r.y + r.h / 2 + 2;
    pos_canvas_circle(c, cx, cy, 14, 3, POS_GRAY_BLACK);
    pos_canvas_fill_rect(c, cx - 6, cy - 16, 12, 12, POS_GRAY_WHITE);
    pos_canvas_line(c, cx, cy - 18, cx, cy - 2, 3, POS_GRAY_BLACK);
}

static void draw_mini_speaker(PosCanvas* c, DlRect r) {
    const int cx = r.x + r.w / 2 - 6;
    const int cy = r.y + r.h / 2;
    pos_canvas_fill_rect(c, cx - 10, cy - 6, 8, 12, POS_GRAY_BLACK);
    for (int i = 0; i < 9; i++) pos_canvas_fill_rect(c, cx - 2 + i, cy - 6 - i, 1, 12 + 2 * i, POS_GRAY_BLACK);
    pos_canvas_line(c, cx + 13, cy - 7, cx + 17, cy, 3, POS_GRAY_BLACK);
    pos_canvas_line(c, cx + 17, cy, cx + 13, cy + 7, 3, POS_GRAY_BLACK);
}

static void draw_mini_auto(PosCanvas* c, DlRect r) {
    // A small "A" badge in the lower right corner: automatic.
    const DlRect badge = { r.x + r.w - 24, r.y + r.h - 24, 20, 20 };
    pos_canvas_circle(c, badge.x + 10, badge.y + 10, 10, 0, POS_GRAY_BLACK);
    desktop_text_box(c, badge, 16, PosFontBold, POS_GRAY_WHITE, PosAlignCenter, "A");
}

static void draw_mini_computer(PosCanvas* c, DlRect r) {
    const int cx = r.x + r.w / 2;
    const int cy = r.y + r.h / 2;
    pos_canvas_round_rect(c, cx - 17, cy - 15, 34, 23, 3, 3, POS_GRAY_BLACK);
    pos_canvas_fill_rect(c, cx - 2, cy + 8, 4, 6, POS_GRAY_BLACK);
    pos_canvas_fill_rect(c, cx - 10, cy + 14, 20, 3, POS_GRAY_BLACK);
}

static void draw_settings_icon(PosCanvas* c, int item, DlRect r) {
    pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, 14, 2, 9);
    switch (item) {
    case DlSetSys: draw_mini_chip(c, r); break;
    case DlSetNet: {
        PosNetStatus net;
        pos_net_status(&net);
        const DlRect wb = { r.x + (r.w - 34) / 2, r.y + (r.h - 28) / 2, 34, 28 };
        desktop_draw_wifi_icon(c, wb, net.connected, net.connected ? dl_wifi_arcs(net.rssi) : 0);
        break;
    }
    case DlSetLock: draw_mini_lock(c, r); break;
    case DlSetSleepAfter: draw_mini_sleep_after(c, r); break;
    case DlSetTime: draw_mini_clock(c, r); break;
    case DlSetSleep: draw_mini_moon(c, r); break;
    case DlSetPickup: draw_mini_pickup(c, r); break;
    case DlSetAutoOff: draw_mini_power(c, r); break;
    case DlSetWifiAuto:
        desktop_draw_wifi_icon(c, (DlRect){ r.x + 9, r.y + 10, 30, 26 }, true, 3);
        draw_mini_auto(c, r);
        break;
    case DlSetNtpAuto:
        draw_mini_clock(c, (DlRect){ r.x - 4, r.y - 4, r.w, r.h });
        draw_mini_auto(c, r);
        break;
    case DlSetSound: draw_mini_speaker(c, r); break;
    case DlSetLink: draw_mini_computer(c, r); break;
    default: break;
    }
}

/* ---- Settings service glue ---- */

static PosSettingId option_setting(int item) {
    switch (item) {
    case DlSetSleepAfter: return PosSettingSleepAfterSec;
    case DlSetSleep: return PosSettingSleepTier;
    case DlSetPickup: return PosSettingPickupWake;
    case DlSetAutoOff: return PosSettingAutoOffMin;
    case DlSetWifiAuto: return PosSettingWifiAuto;
    case DlSetNtpAuto: return PosSettingTimeAutoSync;
    case DlSetBootTune: return PosSettingBootTune;
    case DlSetOffTune: return PosSettingShutdownTune;
    default: return PosSettingCount;
    }
}

static bool light_tier(void) { return pos_setting_get(PosSettingSleepTier) == (uint32_t)PosSleepTierLight; }

// The IMU state does not change after boot: read once, when a row needs it, so the
// CPU-load sampling of pos_sys_info() does not run on every settings redraw.
static bool imu_ok(Desktop* d) {
    if (!d->imu_known) {
        pos_sys_info(&d->sys);
        d->imu_ok = d->sys.imu_ok;
        d->imu_known = true;
    }
    return d->imu_ok;
}

/// Option values in display order; returns the count (0..DL_OPTION_MAX).
static int option_values(int item, uint32_t* out) {
    const PosSettingId id = option_setting(item);
    if (id == PosSettingCount) return 0;
    const int n = pos_setting_choices(id, out, DL_OPTION_MAX);
    return n < DL_OPTION_MAX ? n : DL_OPTION_MAX;
}

int desktop_option_rows(const Desktop* d) {
    uint32_t values[DL_OPTION_MAX];
    return option_values(d->opt_item, values);
}

/* ---- Settings menu: top menu (5 rows) and group pages ---- */

static void settings_summary(Desktop* d, int item, char* sub, size_t size) {
    switch (item) {
    case DlSetSys:
        snprintf(sub, size, "运行 · 硬件 · 电源 · %s", pos_sys_healthy() ? "正常" : "异常");
        break;
    case DlSetNet: {
        PosNetStatus net;
        pos_net_status(&net);
        if (!net.available) {
            snprintf(sub, size, "不可用");
        } else if (net.connected) {
            snprintf(sub, size, "已连接 · %s", net.ssid);
        } else if (net.configured) {
            snprintf(sub, size, "未连接（已保存 %s）", net.ssid);
        } else {
            snprintf(sub, size, "未连接");
        }
        break;
    }
    case DlSetLock:
        snprintf(sub, size, "%s", dl_lock_option_label(pos_lock_timeout_get()));
        break;
    case DlSetTime: {
        PosSysStatus st;
        pos_sys_status(&st);
        if (st.time_valid) {
            dl_format_datetime_long(sub, size, st.unix_sec);
        } else {
            snprintf(sub, size, "时间未设置");
        }
        break;
    }
    case DlSetSound:
        if (pos_setting_get(PosSettingSound) == 0u) {
            snprintf(sub, size, "已关闭");
        } else {
            snprintf(sub, size, "开 · 按键音%s", pos_setting_get(PosSettingKeyClick) != 0u ? "开" : "关");
        }
        break;
    case DlSetLink:
        if (pos_setting_get(PosSettingLink) == 0u) {
            snprintf(sub, size, "已关闭");
        } else {
            PosLinkStatus st;
            pos_link_status(&st);
            snprintf(sub, size, "已开启 · 已配对 %u 台", (unsigned)st.paired_hosts);
        }
        break;
    default:
        if (dl_settings_is_option(item)) {
            const bool imu = item == DlSetPickup ? imu_ok(d) : true;
            dl_option_summary(sub, size, item, pos_setting_get(option_setting(item)), imu, light_tier());
        } else {
            sub[0] = '\0';
        }
        break;
    }
}

/// Summary of a top menu row. Never reads the IMU: 拿起唤醒 is only on the 锁屏与睡眠 group page.
static void top_summary(Desktop* d, int top, char* sub, size_t size) {
    switch (top) {
    case DlTopSys: snprintf(sub, size, "%s", pos_sys_healthy() ? "系统正常" : "系统异常"); break;
    case DlTopNet: {
        PosNetStatus net;
        pos_net_status(&net);
        PosLinkStatus link;
        pos_link_status(&link);
        const char* pc = link.client_active ? " · 电脑已连接" : "";
        if (net.connected) {
            snprintf(sub, size, "%s%s", net.ssid, pc);
        } else {
            snprintf(sub, size, "未连接%s", pc);
        }
        break;
    }
    case DlTopTime: {
        char when[32];
        settings_summary(d, DlSetTime, when, sizeof when);
        snprintf(sub, size, "%s · 自动对时：%s", when, pos_setting_get(PosSettingTimeAutoSync) != 0u ? "开" : "关");
        break;
    }
    case DlTopLock:
        dl_lock_group_summary(sub, size, pos_lock_timeout_get(), pos_setting_get(PosSettingSleepAfterSec));
        break;
    case DlTopSound: settings_summary(d, DlSetSound, sub, size); break;
    default: sub[0] = '\0'; break;
    }
}

static bool on_group(const Desktop* d) { return dl_settings_top_is_group(d->set_group); }

int desktop_settings_rows(const Desktop* d) {
    return on_group(d) ? dl_settings_group_rows(d->set_group) : DL_SETTINGS_TOP;
}

/// Row `slot` of the page on screen: the item it opens and its icon item. On the top
/// menu a row shows the icon of its group's first item (chip, Wi-Fi, clock, lock, speaker).
static int row_item(const Desktop* d, int slot) {
    if (slot < 0 || slot >= desktop_settings_rows(d)) return -1;
    return on_group(d) ? dl_settings_group_item(d->set_group, slot) : dl_settings_group_item(slot, 0);
}

static void row_texts(Desktop* d, int slot, const char** title, char* sub, size_t size) {
    if (on_group(d)) {
        const int item = row_item(d, slot);
        *title = dl_settings_title(item);
        settings_summary(d, item, sub, size);
    } else {
        *title = dl_settings_top_title(slot);
        top_summary(d, slot, sub, size);
    }
}

void desktop_settings_signature(Desktop* d, char* out, size_t size) {
    out[0] = '\0';
    switch (d->view) {
    case DlViewSettings: {
        // Only the rows on screen: the IMU is read when the page that shows 拿起唤醒 is.
        int used = snprintf(out, size, "g%d|", d->set_group);
        for (int slot = 0; slot < desktop_settings_rows(d) && used > 0 && (size_t)used + 1 < size; slot++) {
            const char* title;
            char sub[64];
            row_texts(d, slot, &title, sub, sizeof sub);
            const int n = snprintf(out + used, size - (size_t)used, "%s|", sub);
            if (n < 0) break;
            used += n;
        }
        break;
    }
    case DlViewLock: snprintf(out, size, "lock=%u", (unsigned)pos_lock_timeout_get()); break;
    case DlViewOption:
        snprintf(out, size, "opt=%d:%u:%d", d->opt_item, (unsigned)pos_setting_get(option_setting(d->opt_item)),
                 light_tier() ? 1 : 0);
        break;
    case DlViewLink: desktop_link_signature(out, size); break;
    case DlViewSound:
        snprintf(out, size, "sound=%u:%u:%u:%u", (unsigned)pos_setting_get(PosSettingSound),
                 (unsigned)pos_setting_get(PosSettingKeyClick), (unsigned)pos_setting_get(PosSettingBootTune),
                 (unsigned)pos_setting_get(PosSettingShutdownTune));
        break;
    default: break;
    }
}

void desktop_settings_draw(Desktop* d, PosCanvas* c) {
    const bool group = on_group(d);
    frame_draw(c, group ? dl_settings_top_title(d->set_group) : "设置", NULL, false, "返回");
    const int rows = desktop_settings_rows(d);
    for (int i = 0; i < rows; i++) {
        const int item = row_item(d, i);
        const DlRect row = dl_settings_row(i);
        draw_settings_icon(c, item, dl_settings_row_icon(i));
        const int text_w = DL_RIGHT - 36 - DL_SET_TEXT_X;
        const bool unavailable = group && item == DlSetPickup && !imu_ok(d);
        const char* title;
        char sub[64];
        row_texts(d, i, &title, sub, sizeof sub);
        desktop_text_box(c, (DlRect){ DL_SET_TEXT_X, row.y + 32, text_w, DL_ROW_NAME_SIZE }, DL_ROW_NAME_SIZE,
                         PosFontBold, unavailable ? DL_ROW_SUB_GRAY : POS_GRAY_BLACK, PosAlignLeft, title);
        desktop_text_box(c, (DlRect){ DL_SET_TEXT_X, row.y + 84, text_w, DL_ROW_SUB_SIZE }, DL_ROW_SUB_SIZE,
                         PosFontRegular, DL_ROW_SUB_GRAY, PosAlignLeft, sub);
        if (!unavailable) frame_chevron(c, DL_RIGHT - 16, row.y + (row.h - 22) / 2, 5);
        if (i + 1 < rows) {
            pos_canvas_fill_rect(c, DL_SET_TEXT_X, row.y + row.h - DL_ROW_RULE_H, DL_RIGHT - DL_SET_TEXT_X,
                                 DL_ROW_RULE_H, DL_ROW_RULE_GRAY);
        }
    }
    if (!group) {
        // One page only: no page footer, the version line sits at the bottom.
        char ver[48];
        snprintf(ver, sizeof ver, "PicoOS %s · Read Pico", pos_sys_os_version());
        desktop_text_box(c, (DlRect){ DL_MARGIN, DL_SET_VERSION_Y, DL_SCREEN_W - 2 * DL_MARGIN, 28 }, 22,
                         PosFontRegular, 7, PosAlignCenter, ver);
    }
}

static void open_item(Desktop* d, int item) {
    switch (item) {
    case DlSetSys: desktop_go(d, DlViewSys); break;
    case DlSetNet:
        d->net_parent = DlViewSettings;
        desktop_go(d, DlViewNet);
        break;
    case DlSetLock: desktop_go(d, DlViewLock); break;
    case DlSetTime: desktop_go(d, DlViewTime); break;
    case DlSetSound: desktop_go(d, DlViewSound); break;
    case DlSetLink: desktop_go(d, DlViewLink); break;
    default:
        if (dl_settings_is_option(item)) {
            d->opt_item = item;
            desktop_go(d, DlViewOption);
        }
        break;
    }
}

void desktop_settings_tap_row(Desktop* d, int slot) {
    const int item = row_item(d, slot);
    if (item < 0) return;
    const bool group = on_group(d);
    if (group && item == DlSetPickup && !imu_ok(d)) return;   // "不可用": the tap does nothing
    const DlRect row = dl_settings_row(slot);
    frame_feedback((DlRect){ row.x, row.y, row.w, row.h - DL_ROW_RULE_H });
    if (group) {
        d->set_row = slot;
        open_item(d, item);
        return;
    }
    d->set_top_row = slot;
    if (dl_settings_top_is_group(slot)) {
        d->set_group = slot;
        d->set_row = 0;
        desktop_show(d, DlViewSettings);
        return;
    }
    d->set_group = -1;   // 系统信息 and 声音 open their page straight from the top menu
    open_item(d, item);
}

void desktop_settings_return(Desktop* d) {
    desktop_switch(d, DlViewSettings);
    if (!dl_settings_top_is_group(d->set_group)) d->set_group = -1;
}

/* ---- Radio rows (lock timeout and the M3 option pages) ---- */

static void draw_radio_row(PosCanvas* c, int i, int count, bool active, const char* name, const char* desc) {
    const DlRect row = dl_lock_row(i);
    const int cx = DL_RIGHT - 18;
    const int cy = row.y + row.h / 2;
    const int text_w = cx - 120 - DL_MARGIN;
    if (desc != NULL) {
        desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + DL_OPTION_NAME_DY, text_w, DL_ROW_NAME_SIZE + 8 },
                         DL_ROW_NAME_SIZE, active ? PosFontBold : PosFontRegular, POS_GRAY_BLACK, PosAlignLeft, name);
        desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + DL_OPTION_DESC_DY, text_w, DL_OPTION_DESC_SIZE + 6 },
                         DL_OPTION_DESC_SIZE, PosFontRegular, DL_OPTION_DESC_GRAY, PosAlignLeft, desc);
    } else {
        desktop_text_box(c, (DlRect){ DL_MARGIN, row.y, 380, row.h }, DL_ROW_NAME_SIZE,
                         active ? PosFontBold : PosFontRegular, POS_GRAY_BLACK, PosAlignLeft, name);
    }
    if (active) {
        pos_canvas_circle(c, cx, cy, 14, 0, POS_GRAY_BLACK);
        pos_canvas_circle(c, cx, cy, 5, 0, POS_GRAY_WHITE);
        desktop_text_box(c, (DlRect){ cx - 120, row.y, 88, row.h }, DL_ROW_SUB_SIZE, PosFontBold, 3, PosAlignRight,
                         "当前");
    } else {
        pos_canvas_circle(c, cx, cy, 14, 3, POS_GRAY_BLACK);
    }
    if (i + 1 < count) {
        pos_canvas_fill_rect(c, DL_MARGIN, row.y + row.h - DL_ROW_RULE_H, DL_SCREEN_W - 2 * DL_MARGIN, DL_ROW_RULE_H,
                             DL_ROW_RULE_GRAY);
    }
}

static void draw_hint(PosCanvas* c, const char* hint) {
    desktop_text_box(c, (DlRect){ DL_MARGIN, DL_LOCK_HINT_Y, DL_SCREEN_W - 2 * DL_MARGIN, DL_LOCK_HINT_SIZE + 8 },
                     DL_LOCK_HINT_SIZE, PosFontRegular, 4, PosAlignLeft, hint);
}

static void saved(Desktop* d, esp_err_t err) {
    if (err != ESP_OK) {
        // The value is in effect anyway; only NVS failed (spec §2.2).
        POS_LOGW(DESKTOP_TAG, "setting save failed: %d", (int)err);
        desktop_notice_show(d, "提示", SAVE_FAILED_TEXT);
        return;
    }
    desktop_redraw_page(d);
}

/* ---- Lock screen timeout ---- */

void desktop_lock_draw(Desktop* d, PosCanvas* c) {
    (void)d;
    frame_draw(c, "自动锁屏", NULL, false, "返回");
    draw_hint(c, "无操作超过设定时间后自动锁屏，锁屏时保持联网");
    const int selected = dl_lock_option_index(pos_lock_timeout_get());
    for (int i = 0; i < DL_LOCK_OPTIONS; i++) {
        draw_radio_row(c, i, DL_LOCK_OPTIONS, i == selected, dl_lock_option_label(dl_lock_option_sec(i)), NULL);
    }
}

void desktop_lock_tap_row(Desktop* d, int slot) {
    if (slot < 0 || slot >= DL_LOCK_OPTIONS) return;
    const DlRect row = dl_lock_row(slot);
    frame_feedback((DlRect){ row.x, row.y, row.w, row.h - DL_ROW_RULE_H });
    saved(d, pos_lock_timeout_set(dl_lock_option_sec(slot)));
}

/* ---- M3 option pages ---- */

void desktop_option_draw(Desktop* d, PosCanvas* c) {
    frame_draw(c, dl_settings_title(d->opt_item), NULL, false, "返回");
    draw_hint(c, dl_option_hint(d->opt_item, light_tier()));
    uint32_t values[DL_OPTION_MAX];
    const int n = option_values(d->opt_item, values);
    const uint32_t cur = pos_setting_get(option_setting(d->opt_item));
    for (int i = 0; i < n; i++) {
        const char* label = dl_option_label(d->opt_item, values[i]);
        char num[16];
        if (label == NULL) {
            snprintf(num, sizeof num, "%u", (unsigned)values[i]);
            label = num;
        }
        draw_radio_row(c, i, n, values[i] == cur, label, dl_option_desc(d->opt_item, values[i]));
    }
}

void desktop_option_tap_row(Desktop* d, int slot) {
    uint32_t values[DL_OPTION_MAX];
    const int n = option_values(d->opt_item, values);
    if (slot < 0 || slot >= n) return;
    const DlRect row = dl_lock_row(slot);
    frame_feedback((DlRect){ row.x, row.y, row.w, row.h - DL_ROW_RULE_H });
    const esp_err_t err = pos_setting_set(option_setting(d->opt_item), values[slot]);
    // Tunes: a tap is also a preview (spec §6), even of the current choice.
    if (d->opt_item == DlSetBootTune || d->opt_item == DlSetOffTune) {
        pos_sound_preview((PosTune)values[slot], d->opt_item == DlSetOffTune);
    }
    saved(d, err);
}

/* ---- On / off switch ---- */

void desktop_draw_switch(PosCanvas* c, DlRect row, bool on) {
    const DlRect r = dl_switch_rect(row);
    const int radius = r.h / 2;
    const int knob = radius - 6;
    if (on) {
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, radius, 0, POS_GRAY_BLACK);
        pos_canvas_circle(c, r.x + r.w - radius, r.y + radius, knob, 0, POS_GRAY_WHITE);
    } else {
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, radius, DL_BUTTON_LINE, POS_GRAY_BLACK);
        pos_canvas_circle(c, r.x + radius, r.y + radius, knob, 0, POS_GRAY_BLACK);
    }
}

/* ---- M3.4 sound page ---- */

static PosSettingId sound_switch_setting(int slot) {
    return slot == DlSoundMain ? PosSettingSound : PosSettingKeyClick;
}

void desktop_sound_draw(Desktop* d, PosCanvas* c) {
    (void)d;
    frame_draw(c, "声音", NULL, false, "返回");
    static const char* const k_titles[DL_SOUND_ROWS] = { "总开关", "按键音", "开机音乐", "关机音乐" };
    const bool sound_on = pos_setting_get(PosSettingSound) != 0u;
    for (int i = 0; i < DL_SOUND_ROWS; i++) {
        const DlRect row = dl_settings_row(i);
        const int text_w = DL_RIGHT - DL_SWITCH_W - 24 - DL_MARGIN;
        desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + 32, text_w, DL_ROW_NAME_SIZE }, DL_ROW_NAME_SIZE, PosFontBold,
                         POS_GRAY_BLACK, PosAlignLeft, k_titles[i]);
        const char* sub = "";
        char value[32];
        if (i == DlSoundMain) {
            sub = sound_on ? "开机音乐、提示音和应用的声音" : "所有声音都不播放，包括应用的声音";
        } else if (i == DlSoundKey) {
            sub = "按键和点按屏幕时发出短促的声音";
        } else {
            const int item = i == DlSoundBoot ? DlSetBootTune : DlSetOffTune;
            const char* label = dl_option_label(item, pos_setting_get(option_setting(item)));
            snprintf(value, sizeof value, "%s", label != NULL ? label : "无");
            sub = value;
        }
        desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + 84, text_w, DL_ROW_SUB_SIZE }, DL_ROW_SUB_SIZE,
                         PosFontRegular, DL_ROW_SUB_GRAY, PosAlignLeft, sub);
        if (i == DlSoundMain || i == DlSoundKey) {
            desktop_draw_switch(c, row, pos_setting_get(sound_switch_setting(i)) != 0u);
        } else {
            frame_chevron(c, DL_RIGHT - 16, row.y + (row.h - 22) / 2, 5);
        }
        if (i + 1 < DL_SOUND_ROWS) {
            pos_canvas_fill_rect(c, DL_MARGIN, row.y + row.h - DL_ROW_RULE_H, DL_SCREEN_W - 2 * DL_MARGIN,
                                 DL_ROW_RULE_H, DL_ROW_RULE_GRAY);
        }
    }
    if (!sound_on) {
        desktop_text_box(c, (DlRect){ DL_MARGIN, DL_SOUND_HINT_Y, DL_SCREEN_W - 2 * DL_MARGIN, DL_LOCK_HINT_SIZE + 8 },
                         DL_LOCK_HINT_SIZE, PosFontRegular, 4, PosAlignLeft, "总开关关闭时，下面的设置暂不生效");
    }
}

void desktop_sound_tap_row(Desktop* d, int slot) {
    if (slot < 0 || slot >= DL_SOUND_ROWS) return;
    const DlRect row = dl_settings_row(slot);
    frame_feedback((DlRect){ row.x, row.y, row.w, row.h - DL_ROW_RULE_H });
    if (slot == DlSoundMain || slot == DlSoundKey) {
        const PosSettingId id = sound_switch_setting(slot);
        saved(d, pos_setting_set(id, pos_setting_get(id) != 0u ? 0u : 1u));
        return;
    }
    d->opt_item = slot == DlSoundBoot ? DlSetBootTune : DlSetOffTune;
    desktop_go(d, DlViewOption);
}
