/*
 * Host tests for the M2.2 pure logic: sub-page hit testing and geometry
 * (desktop_logic.c), the on-screen keyboard (dl_keyboard.c), manual time editing
 * (dl_time.c) and the value texts (dl_format.c).
 */
#include <string.h>

#include "desktop_logic.h"
#include "dl_format.h"
#include "dl_keyboard.h"
#include "dl_time.h"
#include "fc_test.h"

#define EXPECT_STR(got, want) FC_EXPECT(strcmp((got), (want)) == 0)

static bool same(DlRect a, DlRect b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static bool inside(DlRect inner, DlRect outer) {
    return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.w <= outer.x + outer.w &&
           inner.y + inner.h <= outer.y + outer.h;
}

static bool overlap(DlRect a, DlRect b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

static DlHit at(const DlHitState* st, DlRect r) {
    return dl_hit_test(st, r.x + r.w / 2, r.y + r.h / 2);
}

/* ---- frame and sub-page hits ---- */

FC_TEST(frame_geometry) {
    FC_EXPECT(same(dl_title_box(false), (DlRect){ 36, 106, 456, 68 }));
    FC_EXPECT(same(dl_title_box(true), (DlRect){ 36, 106, 300, 68 }));
    FC_EXPECT(same(dl_info_row(0), (DlRect){ 36, 200, 612, 62 }));
    const DlRect last = dl_info_row(12);
    FC_EXPECT_EQ_INT(last.y + last.h, 1006);
    FC_EXPECT(last.y + last.h <= DL_CONTENT_Y1);
    FC_EXPECT_EQ_INT(dl_info_row(13).w, 0);
    FC_EXPECT_EQ_INT(dl_info_row(-1).w, 0);
}

FC_TEST(big_buttons) {
    FC_EXPECT(same(dl_big_button(DlViewCard, 0), (DlRect){ 36, 900, 612, 96 }));
    FC_EXPECT_EQ_INT(dl_big_button(DlViewCard, 1).w, 0);
    // Network page: auto row, card, two buttons side by side, saved rows; no overlaps.
    const DlRect b0 = dl_big_button(DlViewNet, 0);
    const DlRect b1 = dl_big_button(DlViewNet, 1);
    FC_EXPECT(same(b0, (DlRect){ 36, 464, 296, 88 }));
    FC_EXPECT(same(b1, (DlRect){ 352, 464, 296, 88 }));
    FC_EXPECT(same(dl_big_button(DlViewNet, 2), DL_NET_AUTO_ROW));
    FC_EXPECT(!overlap(b0, b1));
    FC_EXPECT(!overlap(DL_NET_AUTO_ROW, DL_NET_CARD));
    FC_EXPECT(!overlap(b0, DL_NET_CARD));
    FC_EXPECT(DL_NET_AUTO_ROW.y >= DL_FRAME_RULE_Y + DL_FRAME_RULE_H);
    FC_EXPECT(DL_NET_SAVED_TITLE_Y >= b0.y + b0.h);
    FC_EXPECT(dl_net_saved_row(0).y >= DL_NET_SAVED_TITLE_Y + 48);
    const DlRect last_saved = dl_net_saved_row(DL_NET_SAVED_ROWS - 1);
    FC_EXPECT(last_saved.y + last_saved.h <= DL_CONTENT_Y1);
    FC_EXPECT_EQ_INT(dl_net_saved_row(DL_NET_SAVED_ROWS).w, 0);
    FC_EXPECT(inside(dl_net_forget_button(4), dl_net_saved_row(4)));
    FC_EXPECT_EQ_INT(dl_net_forget_button(5).w, 0);
    FC_EXPECT(inside(dl_switch_rect(DL_NET_AUTO_ROW), DL_NET_AUTO_ROW));
    // Only the "忘记" buttons of the drawn rows react.
    const DlHitState ns = { .view = DlViewNet, .rows_on_page = 2 };
    const DlHit fh = at(&ns, dl_net_forget_button(1));
    FC_EXPECT_EQ_INT(fh.kind, DlHitRow);
    FC_EXPECT_EQ_INT(fh.index, 1);
    FC_EXPECT_EQ_INT(at(&ns, dl_net_forget_button(2)).kind, DlHitNone);
    const DlHit name_hit = dl_hit_test(&ns, DL_MARGIN + 10, dl_net_saved_row(0).y + 20);   // the name: nothing
    FC_EXPECT_EQ_INT(name_hit.kind, DlHitNone);
    FC_EXPECT_EQ_INT(dl_big_button(DlViewNet, 3).w, 0);
    FC_EXPECT(same(dl_big_button(DlViewTime, 0), (DlRect){ 36, 880, 612, 96 }));
    FC_EXPECT(same(dl_big_button(DlViewTime, 1), (DlRect){ 36, 1000, 612, 96 }));
    FC_EXPECT_EQ_INT(dl_big_button(DlViewHome, 0).w, 0);
    FC_EXPECT(!overlap(dl_big_button(DlViewCard, 0), dl_info_row(9)));   // 读写速度 row
}

FC_TEST(hit_sys_page) {
    const DlHitState st = { .view = DlViewSys, .button2 = true };
    FC_EXPECT_EQ_INT(at(&st, DL_BUTTON2).kind, DlHitButton2);
    FC_EXPECT_EQ_INT(at(&st, DL_CLOSE_BUTTON).kind, DlHitClose);
    for (int t = 0; t < DL_SYS_TABS; t++) {
        const DlHit h = at(&st, dl_sys_tab(t));
        FC_EXPECT_EQ_INT(h.kind, DlHitTab);
        FC_EXPECT_EQ_INT(h.index, t);
    }
    FC_EXPECT_EQ_INT(dl_sys_tab(3).w, 0);
    FC_EXPECT_EQ_INT(dl_sys_tab(0).y, 1072);
    FC_EXPECT_EQ_INT(dl_sys_tab(0).h, 88);
    FC_EXPECT_EQ_INT(at(&st, dl_sys_info_row(3)).kind, DlHitNone);
    FC_EXPECT_EQ_INT(dl_sys_info_row(12).y + dl_sys_info_row(12).h, 1006);
    FC_EXPECT(dl_sys_info_row(12).y + dl_sys_info_row(12).h < DL_FOOTER_RULE_Y);
    FC_EXPECT(DL_FOOTER_RULE_Y < dl_sys_tab(0).y);
    FC_EXPECT_EQ_INT(dl_hit_test(&st, 5, 5).kind, DlHitStatusBar);
    const DlHitState off = { .view = DlViewScan, .button2 = false };
    FC_EXPECT_EQ_INT(at(&off, DL_BUTTON2).kind, DlHitNone);             // "重新扫描" while scanning
}

static bool str_is(const char* got, const char* want) { return got != NULL && strcmp(got, want) == 0; }

static bool summary_is(int item, uint32_t value, bool imu_ok, bool light, const char* want) {
    char out[64];
    dl_option_summary(out, sizeof out, item, value, imu_ok, light);
    return strcmp(out, want) == 0;
}

FC_TEST(settings_items_and_pages) {
    // 2026-12-20 (设置菜单整理): one page of entries, in this order; 0.6.5 adds 显示 (6).
    FC_EXPECT_EQ_INT(DL_SETTINGS_TOP, 6);
    FC_EXPECT(str_is(dl_settings_top_title(DlTopSys), "系统信息"));
    FC_EXPECT(str_is(dl_settings_top_title(DlTopNet), "网络与连接"));
    FC_EXPECT(str_is(dl_settings_top_title(DlTopTime), "时间"));
    FC_EXPECT(str_is(dl_settings_top_title(DlTopLock), "锁屏与睡眠"));
    FC_EXPECT(str_is(dl_settings_top_title(DlTopSound), "声音"));
    FC_EXPECT(str_is(dl_settings_top_title(DlTopDisplay), "显示"));
    FC_EXPECT(str_is(dl_settings_top_title(6), ""));
    FC_EXPECT(dl_settings_top_is_group(DlTopDisplay));
    FC_EXPECT_EQ_INT(dl_settings_group_rows(DlTopDisplay), 2);
    FC_EXPECT(dl_settings_is_option(DlSetPageStyle));
    FC_EXPECT(dl_settings_is_option(DlSetClearEvery));
    FC_EXPECT(str_is(dl_settings_title(DlSetPageStyle), "换页画质"));
    FC_EXPECT(str_is(dl_settings_title(DlSetClearEvery), "清除残影"));
    FC_EXPECT(str_is(dl_settings_top_title(-1), ""));
    // Three entries open a group page; 系统信息 and 声音 open their page directly.
    FC_EXPECT(!dl_settings_top_is_group(DlTopSys));
    FC_EXPECT(dl_settings_top_is_group(DlTopNet));
    FC_EXPECT(dl_settings_top_is_group(DlTopTime));
    FC_EXPECT(dl_settings_top_is_group(DlTopLock));
    FC_EXPECT(!dl_settings_top_is_group(DlTopSound));
    FC_EXPECT(!dl_settings_top_is_group(-1));
    FC_EXPECT_EQ_INT(dl_settings_group_item(DlTopSys, 0), DlSetSys);
    FC_EXPECT_EQ_INT(dl_settings_group_item(DlTopSound, 0), DlSetSound);
    FC_EXPECT_EQ_INT(dl_settings_group_rows(DlTopSys), 0);
    FC_EXPECT_EQ_INT(dl_settings_group_rows(DlTopSound), 0);
    // Each group's rows, in order.
    static const int k_net[] = { DlSetNet, DlSetWifiAuto, DlSetLink };
    static const int k_time[] = { DlSetTime, DlSetNtpAuto };
    static const int k_lock[] = { DlSetLock, DlSetSleepAfter, DlSetSleep, DlSetPickup, DlSetAutoOff };
    static const struct { int top; const int* items; int n; } k_groups[] = {
        { DlTopNet, k_net, 3 }, { DlTopTime, k_time, 2 }, { DlTopLock, k_lock, 5 },
    };
    for (size_t g = 0; g < sizeof k_groups / sizeof k_groups[0]; g++) {
        const int top = k_groups[g].top, n = k_groups[g].n;
        FC_EXPECT_EQ_INT(dl_settings_group_rows(top), n);
        FC_EXPECT(n <= DL_SETTINGS_ROWS);
        for (int i = 0; i < n; i++) {
            const int want = k_groups[g].items[i];
            FC_EXPECT_EQ_INT(dl_settings_group_item(top, i), want);
            int slot = -1;
            FC_EXPECT_EQ_INT(dl_settings_item_top(want, &slot), top);
            FC_EXPECT_EQ_INT(slot, i);
        }
        if (n < DL_SETTINGS_ROWS) FC_EXPECT_EQ_INT(dl_settings_group_item(top, n), -1);
    }
    FC_EXPECT_EQ_INT(dl_settings_group_item(DlTopNet, -1), -1);
    FC_EXPECT_EQ_INT(dl_settings_group_item(DlTopDisplay, 0), DlSetPageStyle);
    FC_EXPECT_EQ_INT(dl_settings_group_item(DL_SETTINGS_TOP, 0), -1);
    // Every menu item has exactly one place; the tunes live on the sound page.
    for (int item = 0; item < DL_SETTINGS_TITLES; item++) {
        const int top = dl_settings_item_top(item, NULL);
        if (item == DlSetBootTune || item == DlSetOffTune) {
            FC_EXPECT_EQ_INT(top, -1);
        } else {
            FC_EXPECT(top >= 0 && top < DL_SETTINGS_TOP);
        }
    }
    FC_EXPECT(str_is(dl_settings_title(DlSetNet), "Wi-Fi"));
    FC_EXPECT(str_is(dl_settings_title(DlSetLock), "自动锁屏"));
    FC_EXPECT(str_is(dl_settings_title(DlSetTime), "时间设置"));
    // 锁屏与睡眠 summary.
    char lock_sum[64];
    dl_lock_group_summary(lock_sum, sizeof lock_sum, 60u, 300u);
    FC_EXPECT(str_is(lock_sum, "1 分钟锁屏 · 5 分钟睡眠"));
    dl_lock_group_summary(lock_sum, sizeof lock_sum, 0u, 0u);
    FC_EXPECT(str_is(lock_sum, "永不锁屏 · 锁屏后立即睡眠"));
    dl_lock_group_summary(lock_sum, sizeof lock_sum, 30u, 1800u);
    FC_EXPECT(str_is(lock_sum, "30 秒锁屏 · 30 分钟睡眠"));
    // 0.6.5 显示 summary and option texts.
    char disp_sum[64];
    dl_display_group_summary(disp_sum, sizeof disp_sum, 1u, 30u);
    FC_EXPECT(str_is(disp_sum, "8 级灰度 · 每 30 次换页清残影"));
    dl_display_group_summary(disp_sum, sizeof disp_sum, 2u, 0u);
    FC_EXPECT(str_is(disp_sum, "黑白 · 不自动清残影"));
    FC_EXPECT(str_is(dl_option_label(DlSetClearEvery, 0u), "从不"));
    FC_EXPECT(dl_option_desc(DlSetPageStyle, 1u) != NULL);
    FC_EXPECT(dl_option_label(DlSetPageStyle, 3u) == NULL);
    FC_EXPECT(str_is(dl_settings_title(DlSetSleepAfter), "自动睡眠"));
    FC_EXPECT(dl_settings_is_option(DlSetSleepAfter));
    FC_EXPECT(str_is(dl_option_label(DlSetSleepAfter, 0u), "锁屏后立即"));
    FC_EXPECT(str_is(dl_option_label(DlSetSleepAfter, 60u), "1 分钟"));
    FC_EXPECT(str_is(dl_option_label(DlSetSleepAfter, 300u), "5 分钟"));
    FC_EXPECT(str_is(dl_option_label(DlSetSleepAfter, 600u), "10 分钟"));
    FC_EXPECT(str_is(dl_option_label(DlSetSleepAfter, 1800u), "30 分钟"));
    FC_EXPECT(dl_option_label(DlSetSleepAfter, 30u) == NULL);
    FC_EXPECT(dl_option_hint(DlSetSleepAfter, true)[0] != '\0');
    FC_EXPECT(str_is(dl_settings_title(DlSetLink), "电脑连接"));
    FC_EXPECT(!dl_settings_is_option(DlSetLink));
    FC_EXPECT(str_is(dl_settings_title(DlSetSleep), "睡眠方式"));
    FC_EXPECT(str_is(dl_settings_title(DlSetPickup), "拿起唤醒"));
    FC_EXPECT(str_is(dl_settings_title(DlSetAutoOff), "自动关机"));
    FC_EXPECT(str_is(dl_settings_title(DlSetWifiAuto), "Wi-Fi 自动连接"));
    FC_EXPECT(str_is(dl_settings_title(DlSetNtpAuto), "自动对时"));
    FC_EXPECT(str_is(dl_settings_title(DlSetSound), "声音"));
    FC_EXPECT(str_is(dl_settings_title(DlSetBootTune), "开机音乐"));
    FC_EXPECT(str_is(dl_settings_title(DlSetOffTune), "关机音乐"));
    FC_EXPECT(str_is(dl_settings_title(DL_SETTINGS_TITLES), ""));
    FC_EXPECT(!dl_settings_is_option(DlSetSound));
    FC_EXPECT(dl_settings_is_option(DlSetBootTune));
    FC_EXPECT(dl_settings_is_option(DlSetOffTune));
    FC_EXPECT(!dl_settings_is_option(DlSetLock));
    FC_EXPECT(dl_settings_is_option(DlSetSleep));
    FC_EXPECT(dl_settings_is_option(DlSetNtpAuto));
    // The 6 rows end above the footer rule; the version line sits under the last row.
    const DlRect last = dl_settings_row(DL_SETTINGS_ROWS - 1);
    FC_EXPECT(last.y + last.h <= DL_FOOTER_RULE_Y);
    FC_EXPECT(DL_SET_VERSION_Y >= dl_settings_row(5).y + DL_SET_ROW_H);
    // Both text lines fit inside a row.
    FC_EXPECT(DL_SET_SUB_DY + DL_ROW_SUB_SIZE + 8 <= DL_SET_ROW_H);
    FC_EXPECT(DL_SET_NAME_DY + DL_ROW_NAME_SIZE + 8 <= DL_SET_SUB_DY);
    FC_EXPECT(DL_SET_VERSION_Y + 28 <= DL_FOOTER_RULE_Y);
}

FC_TEST(option_labels_and_summaries) {
    FC_EXPECT(str_is(dl_option_label(DlSetSleep, 0u), "浅睡"));
    FC_EXPECT(str_is(dl_option_label(DlSetSleep, 1u), "软睡"));
    FC_EXPECT(str_is(dl_option_label(DlSetSleep, 2u), "关机"));
    FC_EXPECT(dl_option_label(DlSetSleep, 3u) == NULL);
    static const char* const k_desc[] = {
        "耗电少，按电源键立即回到原来的界面",
        "更省电，短按电源键重新开机",
        "最省电，长按电源键开机",
    };
    for (uint32_t v = 0; v < 3u; v++) FC_EXPECT(str_is(dl_option_desc(DlSetSleep, v), k_desc[v]));
    FC_EXPECT(dl_option_desc(DlSetPickup, 1u) == NULL);
    FC_EXPECT(str_is(dl_option_label(DlSetPickup, 1u), "开"));
    FC_EXPECT(str_is(dl_option_label(DlSetWifiAuto, 0u), "关"));
    FC_EXPECT(str_is(dl_option_label(DlSetNtpAuto, 1u), "开"));
    FC_EXPECT(str_is(dl_option_label(DlSetAutoOff, 0u), "从不"));
    FC_EXPECT(str_is(dl_option_label(DlSetAutoOff, 30u), "30 分钟"));
    FC_EXPECT(str_is(dl_option_label(DlSetAutoOff, 60u), "1 小时"));
    FC_EXPECT(str_is(dl_option_label(DlSetAutoOff, 120u), "2 小时"));
    FC_EXPECT(str_is(dl_option_label(DlSetAutoOff, 240u), "4 小时"));
    FC_EXPECT(dl_option_label(DlSetAutoOff, 45u) == NULL);
    FC_EXPECT(dl_option_label(DlSetLock, 30u) == NULL);
    static const char* const k_tunes[] = { "无", "原创", "欢乐颂", "致爱丽丝", "大华尔兹" };
    for (uint32_t v = 0; v < 5u; v++) {
        FC_EXPECT(str_is(dl_option_label(DlSetBootTune, v), k_tunes[v]));
        FC_EXPECT(str_is(dl_option_label(DlSetOffTune, v), k_tunes[v]));
    }
    FC_EXPECT(dl_option_label(DlSetBootTune, 5u) == NULL);
    FC_EXPECT(dl_option_hint(DlSetBootTune, true)[0] != '\0');
    FC_EXPECT(summary_is(DlSetPickup, 1u, true, true, "开"));
    FC_EXPECT(summary_is(DlSetPickup, 1u, false, true, "不可用"));
    FC_EXPECT(summary_is(DlSetAutoOff, 120u, true, true, "2 小时"));
    FC_EXPECT(summary_is(DlSetAutoOff, 120u, true, false, "仅浅睡时有效"));
    FC_EXPECT(summary_is(DlSetSleep, 1u, false, false, "软睡"));
    FC_EXPECT(summary_is(DlSetAutoOff, 45u, true, true, "45"));
    const char* const hint_light = "浅睡超过设定时间后自动关机";
    const char* const hint_other = "仅浅睡时有效，当前睡眠方式不是浅睡";
    FC_EXPECT(str_is(dl_option_hint(DlSetAutoOff, true), hint_light));
    FC_EXPECT(str_is(dl_option_hint(DlSetAutoOff, false), hint_other));
    FC_EXPECT(dl_option_hint(DlSetSleep, true)[0] != '\0');
    FC_EXPECT(dl_option_hint(DlSetPickup, true)[0] != '\0');
    FC_EXPECT(dl_option_hint(DlSetWifiAuto, true)[0] != '\0');
    FC_EXPECT(dl_option_hint(DlSetNtpAuto, true)[0] != '\0');
    // Option rows fit above the footer (6 rows max) and the description fits the row.
    const DlRect r = dl_lock_row(DL_OPTION_MAX - 1);
    FC_EXPECT(r.y + r.h <= DL_FOOTER_RULE_Y);
    FC_EXPECT(DL_OPTION_DESC_DY + DL_OPTION_DESC_SIZE + 6 <= DL_LOCK_ROW_H);
    const DlHitState os = { .view = DlViewOption, .rows_on_page = 3 };
    FC_EXPECT_EQ_INT(at(&os, dl_lock_row(2)).index, 2);
    FC_EXPECT_EQ_INT(at(&os, dl_lock_row(3)).kind, DlHitNone);
}

FC_TEST(lock_options_and_settings_hits) {
    FC_EXPECT_EQ_INT(dl_lock_option_sec(0), 30u);
    FC_EXPECT_EQ_INT(dl_lock_option_sec(3), 300u);
    FC_EXPECT_EQ_INT(dl_lock_option_sec(5), 0u);
    FC_EXPECT_EQ_INT(dl_lock_option_index(0u), 5);
    FC_EXPECT_EQ_INT(dl_lock_option_index(999u), 3);
    EXPECT_STR(dl_lock_option_label(30u), "30 秒");
    EXPECT_STR(dl_lock_option_label(0u), "永不锁屏");
    const DlHitState ss = { .view = DlViewSettings, .rows_on_page = DL_SETTINGS_ROWS };
    FC_EXPECT_EQ_INT(at(&ss, dl_settings_row(0)).kind, DlHitRow);
    FC_EXPECT_EQ_INT(at(&ss, dl_settings_row(3)).index, 3);
    FC_EXPECT_EQ_INT(dl_settings_row_icon(0).w, DL_SET_ICON);
    FC_EXPECT_EQ_INT(at(&ss, dl_settings_row(4)).index, 4);
    FC_EXPECT_EQ_INT(at(&ss, dl_settings_row(5)).index, 5);
    FC_EXPECT_EQ_INT(dl_settings_row(6).w, 0);
    const DlHitState ss2 = { .view = DlViewSettings, .rows_on_page = 5, .has_prev = true };
    FC_EXPECT_EQ_INT(at(&ss2, dl_settings_row(4)).kind, DlHitRow);
    const DlHitState snd = { .view = DlViewSound, .rows_on_page = DL_SOUND_ROWS };
    FC_EXPECT_EQ_INT(at(&snd, dl_settings_row(DlSoundOff)).index, DlSoundOff);
    FC_EXPECT_EQ_INT(at(&snd, dl_settings_row(4)).kind, DlHitNone);
    FC_EXPECT_EQ_INT(at(&ss2, DL_PREV_BUTTON).kind, DlHitPrev);
    const DlHitState ls = { .view = DlViewLock, .rows_on_page = DL_LOCK_OPTIONS };
    FC_EXPECT_EQ_INT(at(&ls, dl_lock_row(5)).index, 5);
    FC_EXPECT_EQ_INT(dl_lock_row(6).w, 0);
}

FC_TEST(hit_big_buttons_follow_mask) {
    DlHitState st = { .view = DlViewNet, .big_mask = 0x5 };
    FC_EXPECT_EQ_INT(at(&st, dl_big_button(DlViewNet, 0)).kind, DlHitBig);
    FC_EXPECT_EQ_INT(at(&st, dl_big_button(DlViewNet, 1)).kind, DlHitNone);
    const DlHit h = at(&st, dl_big_button(DlViewNet, 2));
    FC_EXPECT_EQ_INT(h.kind, DlHitBig);
    FC_EXPECT_EQ_INT(h.index, 2);
    FC_EXPECT_EQ_INT(dl_big_button(DlViewNet, 3).w, 0);
    st.view = DlViewCard;
    st.big_mask = 1;
    FC_EXPECT_EQ_INT(at(&st, dl_big_button(DlViewCard, 0)).kind, DlHitBig);
    st.big_mask = 0;
    FC_EXPECT_EQ_INT(at(&st, dl_big_button(DlViewCard, 0)).kind, DlHitNone);
    FC_EXPECT(dl_hit_has_feedback((DlHit){ DlHitBig, 0 }));
    FC_EXPECT(dl_hit_has_feedback((DlHit){ DlHitTile, 2 }));
    FC_EXPECT(dl_hit_has_feedback((DlHit){ DlHitButton2, 0 }));
    FC_EXPECT(!dl_hit_has_feedback((DlHit){ DlHitClose, 0 }));
    FC_EXPECT(!dl_hit_has_feedback((DlHit){ DlHitKey, 3 }));
}

FC_TEST(hit_time_page) {
    const DlHitState st = { .view = DlViewTime, .big_mask = 0x3 };
    for (int c = 0; c < DL_TCOLS; c++) {
        const DlHit up = at(&st, dl_time_up(c));
        const DlHit down = at(&st, dl_time_down(c));
        FC_EXPECT_EQ_INT(up.kind, DlHitTimeUp);
        FC_EXPECT_EQ_INT(up.index, c);
        FC_EXPECT_EQ_INT(down.kind, DlHitTimeDown);
        FC_EXPECT_EQ_INT(down.index, c);
        FC_EXPECT_EQ_INT(at(&st, dl_time_num(c)).kind, DlHitNone);
    }
    FC_EXPECT(same(dl_time_up(0), (DlRect){ 36, 420, 112, 88 }));
    FC_EXPECT(same(dl_time_num(4), (DlRect){ 536, 508, 112, 100 }));
    FC_EXPECT_EQ_INT(dl_time_num(4).x + dl_time_num(4).w, DL_RIGHT);
    FC_EXPECT(same(dl_time_down(2), (DlRect){ 286, 608, 112, 88 }));
    FC_EXPECT_EQ_INT(dl_time_label(0).y + dl_time_label(0).h, 734);
    FC_EXPECT_EQ_INT(dl_time_up(5).w, 0);
    FC_EXPECT_EQ_INT(dl_hit_test(&st, 148, 450).kind, DlHitNone);       // the 13 px gap
    FC_EXPECT_EQ_INT(at(&st, dl_big_button(DlViewTime, 1)).index, 1);
    FC_EXPECT(inside(dl_time_num(2), DL_TNUM_ROW));
}

FC_TEST(hit_password_page) {
    DlHitState st = { .view = DlViewPass, .keyboard = true, .kb_layout = DlKbLetters };
    FC_EXPECT_EQ_INT(at(&st, DL_PASS_SHOW).kind, DlHitShowHide);
    FC_EXPECT_EQ_INT(at(&st, DL_CLOSE_BUTTON).kind, DlHitClose);       // "取消"
    FC_EXPECT_EQ_INT(at(&st, DL_PASS_BOX).kind, DlHitNone);
    const DlHit k = dl_hit_test(&st, 9, 600);                             // "1"
    FC_EXPECT_EQ_INT(k.kind, DlHitKey);
    FC_EXPECT_EQ_INT(k.index, 0);
    st.keyboard = false;                                                  // connecting: no keys
    FC_EXPECT_EQ_INT(dl_hit_test(&st, 9, 600).kind, DlHitNone);
    FC_EXPECT_EQ_INT(at(&st, DL_PASS_SHOW).kind, DlHitNone);
}

/* ---- keyboard ---- */

static DlKey key(DlKbLayout layout, int i) {
    DlKey keys[DL_KB_MAX_KEYS];
    const int n = dl_kb_layout(layout, keys, DL_KB_MAX_KEYS);
    return i < n ? keys[i] : (DlKey){ { 0, 0, 0, 0 }, DlKeyChar, 0 };
}

static int find(DlKbLayout layout, DlKeyKind kind, char ch) {
    DlKey keys[DL_KB_MAX_KEYS];
    const int n = dl_kb_layout(layout, keys, DL_KB_MAX_KEYS);
    for (int i = 0; i < n; i++) {
        if (keys[i].kind == kind && (kind != DlKeyChar || keys[i].ch == ch)) return i;
    }
    return -1;
}

static int press(DlKbInput* in, DlKeyKind kind, char ch) {
    return dl_kb_press(in, find(in->layout, kind, ch));
}

static bool is_time(const DlTimeEdit* t, int y, int mo, int d, int h, int mi) {
    return t->year == y && t->month == mo && t->day == d && t->hour == h && t->minute == mi;
}

static void type(DlKbInput* in, const char* s) {
    for (; *s != '\0'; s++) dl_kb_press(in, find(in->layout, *s == ' ' ? DlKeySpace : DlKeyChar, *s));
}

FC_TEST(kb_letters_layout) {
    DlKey keys[DL_KB_MAX_KEYS];
    FC_EXPECT_EQ_INT(dl_kb_layout(DlKbLetters, keys, DL_KB_MAX_KEYS), 41);
    FC_EXPECT(same(keys[0].r, (DlRect){ 9, 600, 60, 96 }));
    FC_EXPECT(same(keys[9].r, (DlRect){ 603, 600, 60, 96 }));
    FC_EXPECT_EQ_INT(keys[9].r.x + keys[9].r.w, 663);                   // 9 + 10 x 60 + 9 x 6
    FC_EXPECT_EQ_INT(keys[10].ch, 'q');
    FC_EXPECT_EQ_INT(keys[10].r.y, 706);
    FC_EXPECT_EQ_INT(keys[20].ch, 'a');
    FC_EXPECT(same(keys[20].r, (DlRect){ 48, 812, 60, 96 }));          // 9 keys centred
    FC_EXPECT_EQ_INT(keys[29].kind, DlKeyShift);
    FC_EXPECT(same(keys[29].r, (DlRect){ 15, 918, 93, 96 }));
    FC_EXPECT_EQ_INT(keys[30].ch, 'z');
    FC_EXPECT_EQ_INT(keys[30].r.x, 114);
    FC_EXPECT_EQ_INT(keys[37].kind, DlKeyBack);
    FC_EXPECT(same(keys[37].r, (DlRect){ 576, 918, 93, 96 }));
    FC_EXPECT(same(keys[38].r, (DlRect){ 13, 1024, 140, 96 }));        // 符号
    FC_EXPECT(same(keys[39].r, (DlRect){ 165, 1024, 324, 96 }));       // 空格
    FC_EXPECT(same(keys[40].r, (DlRect){ 501, 1024, 170, 96 }));       // 连接
    FC_EXPECT_EQ_INT(keys[40].kind, DlKeyConnect);
    for (int i = 0; i < 41; i++) {
        FC_EXPECT(inside(keys[i].r, DL_KB_AREA));
        for (int j = i + 1; j < 41; j++) FC_EXPECT(!overlap(keys[i].r, keys[j].r));
    }
    FC_EXPECT_EQ_INT(DL_KB_AREA.y + DL_KB_AREA.h, 1120);
}

FC_TEST(kb_symbols_layout) {
    DlKey keys[DL_KB_MAX_KEYS];
    const int n = dl_kb_layout(DlKbSymbols, keys, DL_KB_MAX_KEYS);
    FC_EXPECT_EQ_INT(n, 35);
    static const char k_all[] = "!@#$%^&*()-_=+[]{};:'\",.<>/?\\";
    for (int i = 0; i < 29; i++) FC_EXPECT_EQ_INT(keys[i].ch, k_all[i]);
    FC_EXPECT_EQ_INT(keys[29].ch, '~');
    FC_EXPECT_EQ_INT(keys[29].r.x, 114);
    FC_EXPECT_EQ_INT(keys[30].ch, '|');
    FC_EXPECT_EQ_INT(keys[31].kind, DlKeyBack);
    FC_EXPECT_EQ_INT(keys[31].r.x, 576);                                 // where it was
    FC_EXPECT_EQ_INT(dl_kb_hit(DlKbSymbols, 20, 950), -1);               // no ⇧ here
    FC_EXPECT_EQ_INT(dl_kb_hit(DlKbSymbols, 400, 950), -1);              // empty letter place
    FC_EXPECT_EQ_INT(dl_kb_hit(DlKbLetters, 20, 950), 29);
    FC_EXPECT_EQ_INT(dl_kb_hit(DlKbLetters, 69, 650), -1);               // gap between 1 and 2
    FC_EXPECT_EQ_INT(dl_kb_hit(DlKbLetters, 8, 650), -1);
    FC_EXPECT_EQ_INT(dl_kb_hit(DlKbLetters, 300, 1121), -1);
}

FC_TEST(kb_typing_and_shift) {
    DlKbInput in;
    dl_kb_reset(&in);
    FC_EXPECT(!dl_kb_can_connect(&in));
    FC_EXPECT_EQ_INT(press(&in, DlKeyConnect, 0), DlKbChangedNone);
    type(&in, "ab1");
    EXPECT_STR(in.text, "ab1");
    FC_EXPECT(dl_kb_can_connect(&in));
    const int shift = find(DlKbLetters, DlKeyShift, 0);
    FC_EXPECT_EQ_INT(dl_kb_press(&in, shift), DlKbChangedLayout);       // once
    char label[8];
    const DlKey q = key(DlKbLetters, 10);
    dl_kb_label(&in, &q, label, sizeof label);
    EXPECT_STR(label, "Q");
    const int both = DlKbChangedText | DlKbChangedLayout;
    FC_EXPECT_EQ_INT(press(&in, DlKeyChar, 'c'), both);
    type(&in, "d");
    EXPECT_STR(in.text, "ab1Cd");                                         // back to lower case
    dl_kb_press(&in, shift);
    dl_kb_press(&in, shift);                                              // locked
    FC_EXPECT_EQ_INT(in.shift, DlShiftLock);
    type(&in, "xy");
    EXPECT_STR(in.text, "ab1CdXY");
    dl_kb_press(&in, shift);
    FC_EXPECT_EQ_INT(in.shift, DlShiftOff);
    FC_EXPECT_EQ_INT(press(&in, DlKeyBack, 0), DlKbChangedText);
    EXPECT_STR(in.text, "ab1CdX");
    type(&in, " ");
    FC_EXPECT_EQ_INT(in.len, 7);
    FC_EXPECT_EQ_INT(press(&in, DlKeyConnect, 0), DlKbConnect);
}

FC_TEST(kb_symbols_and_mode) {
    DlKbInput in;
    dl_kb_reset(&in);
    const int mode = find(DlKbLetters, DlKeyMode, 0);
    press(&in, DlKeyShift, 0);
    FC_EXPECT_EQ_INT(dl_kb_press(&in, mode), DlKbChangedLayout);
    FC_EXPECT_EQ_INT(in.layout, DlKbSymbols);
    FC_EXPECT_EQ_INT(in.shift, DlShiftOff);                              // mode clears shift
    char label[16];
    const DlKey m = key(DlKbSymbols, find(DlKbSymbols, DlKeyMode, 0));
    dl_kb_label(&in, &m, label, sizeof label);
    EXPECT_STR(label, "字母");
    type(&in, "@\\~|");
    EXPECT_STR(in.text, "@\\~|");
    dl_kb_press(&in, find(DlKbSymbols, DlKeyMode, 0));
    FC_EXPECT_EQ_INT(in.layout, DlKbLetters);
    const DlKey m2 = key(DlKbLetters, mode);
    dl_kb_label(&in, &m2, label, sizeof label);
    EXPECT_STR(label, "符号");
    const DlKey sp = key(DlKbLetters, find(DlKbLetters, DlKeySpace, 0));
    dl_kb_label(&in, &sp, label, sizeof label);
    EXPECT_STR(label, "空格");
}

FC_TEST(kb_max_64_bytes_and_hidden) {
    DlKbInput in;
    dl_kb_reset(&in);
    for (int i = 0; i < 70; i++) press(&in, DlKeyChar, 'a' + i % 26);
    FC_EXPECT_EQ_INT(in.len, DL_PASS_MAX);
    FC_EXPECT_EQ_INT((int)strlen(in.text), 64);
    FC_EXPECT_EQ_INT(press(&in, DlKeyChar, 'q'), DlKbChangedNone);
    FC_EXPECT_EQ_INT(press(&in, DlKeySpace, 0), DlKbChangedNone);
    char shown[DL_PASS_MAX * 3 + 1];
    dl_kb_display(&in, shown, sizeof shown);
    FC_EXPECT_EQ_INT((int)strlen(shown), 64);
    in.hidden = true;
    dl_kb_display(&in, shown, sizeof shown);
    FC_EXPECT_EQ_INT((int)strlen(shown), 64);                            // 64 x "*"
    DlKbInput two;
    dl_kb_reset(&two);
    type(&two, "ab");
    two.hidden = true;
    dl_kb_display(&two, shown, sizeof shown);
    EXPECT_STR(shown, "**");
    char tiny[2];
    dl_kb_display(&two, tiny, sizeof tiny);                               // truncated, still terminated
    EXPECT_STR(tiny, "*");
}

/* ---- time ---- */

FC_TEST(time_leap_and_days) {
    FC_EXPECT(dl_is_leap(2024));
    FC_EXPECT(!dl_is_leap(2026));
    FC_EXPECT(!dl_is_leap(2100));
    FC_EXPECT(dl_is_leap(2000));
    FC_EXPECT_EQ_INT(dl_days_in_month(2024, 2), 29);
    FC_EXPECT_EQ_INT(dl_days_in_month(2026, 2), 28);
    FC_EXPECT_EQ_INT(dl_days_in_month(2026, 4), 30);
    FC_EXPECT_EQ_INT(dl_days_in_month(2026, 12), 31);
}

FC_TEST(time_init) {
    DlTimeEdit t;
    dl_time_edit_init(&t, false, 0);
    FC_EXPECT(is_time(&t, 2026, 1, 1, 0, 0));
    dl_time_edit_init(&t, true, 1797343500u);                             // 2026-12-15 14:05
    FC_EXPECT(is_time(&t, 2026, 12, 15, 14, 5));
    dl_time_edit_init(&t, true, 0);                                       // 1970: clamped
    FC_EXPECT_EQ_INT(t.year, 2024);
    char b[8];
    dl_time_edit_init(&t, true, 1797343500u);
    dl_time_edit_field_text(&t, DlTimeMinute, b, sizeof b);
    EXPECT_STR(b, "05");
    dl_time_edit_field_text(&t, DlTimeYear, b, sizeof b);
    EXPECT_STR(b, "2026");
    EXPECT_STR(dl_time_field_label(DlTimeDay), "日");
    EXPECT_STR(dl_time_field_label(DlTimeMinute), "分");
}

FC_TEST(time_step_wraps_and_corrects_day) {
    DlTimeEdit t = { 2099, 12, 31, 23, 59 };
    FC_EXPECT(!dl_time_edit_step(&t, DlTimeMinute, +1));
    FC_EXPECT_EQ_INT(t.minute, 0);
    FC_EXPECT_EQ_INT(t.hour, 23);                                        // no carry
    dl_time_edit_step(&t, DlTimeHour, +1);
    FC_EXPECT_EQ_INT(t.hour, 0);
    dl_time_edit_step(&t, DlTimeYear, +1);
    FC_EXPECT_EQ_INT(t.year, 2024);
    dl_time_edit_step(&t, DlTimeYear, -1);
    FC_EXPECT_EQ_INT(t.year, 2099);
    dl_time_edit_step(&t, DlTimeDay, +1);
    FC_EXPECT_EQ_INT(t.day, 1);
    dl_time_edit_step(&t, DlTimeDay, -1);
    FC_EXPECT_EQ_INT(t.day, 31);
    // 31 January -> February: the day follows.
    t = (DlTimeEdit){ 2024, 1, 31, 8, 0 };
    FC_EXPECT(dl_time_edit_step(&t, DlTimeMonth, +1));
    FC_EXPECT_EQ_INT(t.day, 29);                                         // leap year
    FC_EXPECT(dl_time_edit_step(&t, DlTimeYear, +1));
    FC_EXPECT_EQ_INT(t.day, 28);                                         // 2025
    FC_EXPECT(!dl_time_edit_step(&t, DlTimeDay, +1));
    FC_EXPECT_EQ_INT(t.day, 1);                                          // wraps in February
    t = (DlTimeEdit){ 2026, 1, 15, 8, 0 };
    FC_EXPECT(!dl_time_edit_step(&t, DlTimeMonth, -1));
    FC_EXPECT_EQ_INT(t.month, 12);
}

FC_TEST(time_unix_round_trip) {
    const DlTimeEdit t = { 2026, 12, 15, 14, 5 };
    FC_EXPECT(dl_time_edit_unix(&t) == 1797343500u);
    const DlTimeEdit leap = { 2024, 2, 29, 0, 0 };
    FC_EXPECT(dl_time_edit_unix(&leap) == 1709164800u);
    const DlTimeEdit last = { 2099, 12, 31, 23, 59 };
    DlTimeEdit back;
    dl_time_edit_init(&back, true, dl_time_edit_unix(&last));
    FC_EXPECT(is_time(&back, 2099, 12, 31, 23, 59));
    char b[32];
    dl_format_datetime_long(b, sizeof b, 1797343500u);
    EXPECT_STR(b, "2026-12-15  14:05");
    dl_format_datetime_short(b, sizeof b, 1797343500u);
    EXPECT_STR(b, "12-15 14:05");
}

/* ---- value texts ---- */

FC_TEST(fmt_sizes) {
    char b[32];
    dl_fmt_size(b, sizeof b, 512);
    EXPECT_STR(b, "512 B");
    dl_fmt_size(b, sizeof b, 6963);
    EXPECT_STR(b, "6.8 KB");
    dl_fmt_size(b, sizeof b, 36 * 1024);
    EXPECT_STR(b, "36 KB");
    dl_fmt_size(b, sizeof b, 1288490189ull);
    EXPECT_STR(b, "1.2 GB");
    dl_fmt_size(b, sizeof b, 64000000000ull);
    EXPECT_STR(b, "59.6 GB");
    dl_fmt_kib(b, sizeof b, 182 * 1024 + 100);
    EXPECT_STR(b, "182 KB");
    dl_fmt_mib1(b, sizeof b, 5348000);
    EXPECT_STR(b, "5.1 MB");
    dl_fmt_mib0(b, sizeof b, 16ull << 20);
    EXPECT_STR(b, "16 MB");
    dl_fmt_free_total(b, sizeof b, 182 * 1024, 320 * 1024, false);
    EXPECT_STR(b, "可用 182 KB / 共 320 KB");
    dl_fmt_firmware(b, sizeof b, 1541406, 4ull << 20);
    EXPECT_STR(b, "1.47 MB / 分区 4.0 MB");
}

FC_TEST(fmt_system) {
    char b[64];
    dl_fmt_uptime(b, sizeof b, 15 * 60 + 59);
    EXPECT_STR(b, "15 分");
    dl_fmt_uptime(b, sizeof b, 2 * 3600 + 13 * 60);
    EXPECT_STR(b, "2 小时 13 分");
    dl_fmt_uptime(b, sizeof b, 27 * 3600);
    EXPECT_STR(b, "1 天 3 小时");
    dl_fmt_reset_reason(b, sizeof b, 1);
    EXPECT_STR(b, "上电");
    dl_fmt_reset_reason(b, sizeof b, 4);
    EXPECT_STR(b, "崩溃后重启");
    dl_fmt_reset_reason(b, sizeof b, 6);
    EXPECT_STR(b, "看门狗");
    dl_fmt_reset_reason(b, sizeof b, 9);
    EXPECT_STR(b, "其它（9）");
    dl_fmt_build(b, sizeof b, "Dec 15 2026 20:30:12");
    EXPECT_STR(b, "2026-12-15 20:30");
    dl_fmt_build(b, sizeof b, "custom");
    EXPECT_STR(b, "custom");
    dl_fmt_cpu_load(b, sizeof b, false, 2, 0, 0);
    EXPECT_STR(b, "—");
    dl_fmt_cpu_load(b, sizeof b, true, 2, 12, 3);
    EXPECT_STR(b, "核 0 12% · 核 1 3%");
    dl_fmt_app_heap(b, sizeof b, false, 0, 3ull << 20);
    EXPECT_STR(b, "空闲 / 3.0 MB");
    dl_fmt_app_heap(b, sizeof b, true, 64 * 1024, 3ull << 20);
    EXPECT_STR(b, "已用 64 KB / 3.0 MB");
    const uint8_t mac[6] = { 0x84, 0xC7, 0xBB, 0x5F, 0x71, 0xA4 };
    dl_fmt_mac(b, sizeof b, mac);
    EXPECT_STR(b, "84:C7:BB:5F:71:A4");
    dl_fmt_vcom(b, sizeof b, 1540, true);
    EXPECT_STR(b, "1540 mV（出厂值，只读）");
    dl_fmt_battery(b, sizeof b, true, 3950, 872);
    EXPECT_STR(b, "3.95 V · 87%");
    dl_fmt_temp(b, sizeof b, 3210);
    EXPECT_STR(b, "32.1 °C");
    dl_fmt_temp(b, sizeof b, -530);
    EXPECT_STR(b, "-5.3 °C");
    dl_fmt_faults(b, sizeof b, 4);
    EXPECT_STR(b, "0x00000004");
    dl_fmt_guard(b, sizeof b, true, true, 0);
    EXPECT_STR(b, "正常 · 已封锁 · 拦截 0 次");
    dl_fmt_guard(b, sizeof b, false, true, 0);
    EXPECT_STR(b, "未通过");
    EXPECT_STR(dl_fmt_charge(true, true), "已充满");
}

FC_TEST(fmt_card) {
    char b[64];
    EXPECT_STR(dl_fmt_card_status(DlCardOk), "已挂载");
    EXPECT_STR(dl_fmt_card_status(DlCardNone), "未插卡");
    dl_fmt_fs(b, sizeof b, 32, 32768);
    EXPECT_STR(b, "FAT32 · 簇 32 KB");
    dl_fmt_fs(b, sizeof b, 0, 0);
    EXPECT_STR(b, "未知");
    dl_fmt_card_apps(b, sizeof b, 5, 36 * 1024);
    EXPECT_STR(b, "5 个 · 36 KB");
    FC_EXPECT_EQ_INT(dl_usage_fill(1, 2, 606), 303);
    FC_EXPECT_EQ_INT(dl_usage_fill(5, 0, 606), 0);
    FC_EXPECT_EQ_INT(dl_usage_fill(9, 5, 606), 606);
    dl_fmt_speed(b, sizeof b, false, false, false, 0, 0);
    EXPECT_STR(b, "未测试");
    dl_fmt_speed(b, sizeof b, true, true, true, 0, 0);
    EXPECT_STR(b, "测试中…");
    dl_fmt_speed(b, sizeof b, false, true, false, 0, 0);
    EXPECT_STR(b, "测试失败");
    dl_fmt_speed(b, sizeof b, false, true, true, 3277, 8704);
    EXPECT_STR(b, "写 3.2 MB/s · 读 8.5 MB/s");
}

FC_TEST(fmt_network) {
    char b[64];
    FC_EXPECT_EQ_INT(dl_signal_level(-60), DlSignalStrong);
    FC_EXPECT_EQ_INT(dl_signal_level(-61), DlSignalMedium);
    FC_EXPECT_EQ_INT(dl_signal_level(-75), DlSignalMedium);
    FC_EXPECT_EQ_INT(dl_signal_level(-76), DlSignalWeak);
    FC_EXPECT_EQ_INT(dl_signal_bars(DlSignalStrong), 4);
    FC_EXPECT_EQ_INT(dl_signal_bars(DlSignalWeak), 2);
    dl_fmt_ap_detail(b, sizeof b, -50, true);
    EXPECT_STR(b, "信号 强 · 加密");
    dl_fmt_ap_detail(b, sizeof b, -80, false);
    EXPECT_STR(b, "信号 弱 · 开放");
    EXPECT_STR(dl_fmt_net_activity(true, DlNetIdle), "空闲");
    EXPECT_STR(dl_fmt_net_activity(true, DlNetSyncing), "对时中…");
    EXPECT_STR(dl_fmt_net_activity(false, DlNetIdle), "不可用");
    const char* cs = dl_fmt_net_conn_state(false, true, DlNetIdle);
    EXPECT_STR(cs, "不可用");
    cs = dl_fmt_net_conn_state(true, true, DlNetIdle);
    EXPECT_STR(cs, "已连接");
    cs = dl_fmt_net_conn_state(true, false, DlNetIdle);
    EXPECT_STR(cs, "未连接");
    cs = dl_fmt_net_conn_state(true, false, DlNetConnecting);
    EXPECT_STR(cs, "正在连接…");
    cs = dl_fmt_net_conn_state(true, true, DlNetSyncing);
    EXPECT_STR(cs, "同步中…");
    dl_fmt_last_sync(b, sizeof b, false, 0, DlNetResultNone);
    EXPECT_STR(b, "从未");
    dl_fmt_last_sync(b, sizeof b, true, 1797343500u, DlNetResultOk);
    EXPECT_STR(b, "12-15 14:05 · 成功");
    dl_fmt_last_sync(b, sizeof b, false, 0, DlNetResultAuthFailed);
    EXPECT_STR(b, "失败 · 密码错误");
    dl_fmt_offset(b, sizeof b, true, 3);
    EXPECT_STR(b, "+3 秒");
    dl_fmt_offset(b, sizeof b, true, -12);
    EXPECT_STR(b, "-12 秒");
    dl_fmt_offset(b, sizeof b, false, 3);
    EXPECT_STR(b, "—");
    EXPECT_STR(dl_pass_error(DlNetResultAuthFailed), "密码错误");
    EXPECT_STR(dl_pass_error(DlNetResultNotFound), "找不到这个网络");
    EXPECT_STR(dl_pass_error(DlNetResultNoIp), "拿不到网络地址");
    EXPECT_STR(dl_pass_error(DlNetResultError), "连接超时");
}

FC_TEST(link_page_texts_and_hits) {
    char t[48];
    dl_link_address(t, sizeof t, false, false, true, "192.168.1.23", 7880);
    FC_EXPECT(str_is(t, "未开启"));
    dl_link_address(t, sizeof t, true, false, false, "", 7880);
    FC_EXPECT(str_is(t, "未连接 Wi-Fi"));
    dl_link_address(t, sizeof t, true, false, true, "", 7880);
    FC_EXPECT(str_is(t, "正在启动"));
    dl_link_address(t, sizeof t, true, true, true, "192.168.1.23", 7880);
    FC_EXPECT(str_is(t, "192.168.1.23:7880"));
    dl_link_paired(t, sizeof t, 0);
    FC_EXPECT(str_is(t, "没有"));
    dl_link_paired(t, sizeof t, 3);
    FC_EXPECT(str_is(t, "3 台"));
    // Page: only the switch row and the big button react.
    const DlHitState lp = { .view = DlViewLink, .rows_on_page = 1, .big_mask = 1 };
    FC_EXPECT_EQ_INT(at(&lp, dl_settings_row(DlLinkSwitch)).kind, DlHitRow);
    FC_EXPECT_EQ_INT(at(&lp, dl_settings_row(DlLinkAddress)).kind, DlHitNone);
    FC_EXPECT_EQ_INT(at(&lp, dl_big_button(DlViewLink, 0)).kind, DlHitBig);
    const int below = dl_settings_row(DlLinkPaired).y + DL_SET_ROW_H;
    FC_EXPECT(dl_big_button(DlViewLink, 0).y >= below);
    const DlHitState none = { .view = DlViewLink, .rows_on_page = 1, .big_mask = 0 };
    FC_EXPECT_EQ_INT(at(&none, dl_big_button(DlViewLink, 0)).kind, DlHitNone);
    // Prompt box: only its buttons, before a notice.
    const DlHitState pair = { .view = DlViewHome, .link_prompt = DlLinkPromptPair, .notice_open = true };
    FC_EXPECT_EQ_INT(at(&pair, DL_LINK_CANCEL).kind, DlHitLinkCancel);
    FC_EXPECT_EQ_INT(at(&pair, DL_NOTICE_OK).kind, DlHitNone);
    FC_EXPECT_EQ_INT(at(&pair, dl_tile_rect(0)).kind, DlHitNone);
    const DlHitState ota = { .view = DlViewSettings, .link_prompt = DlLinkPromptOta, .rows_on_page = 5 };
    FC_EXPECT_EQ_INT(at(&ota, DL_LINK_NO).kind, DlHitLinkCancel);
    FC_EXPECT_EQ_INT(at(&ota, DL_LINK_YES).kind, DlHitLinkAccept);
    FC_EXPECT_EQ_INT(at(&ota, DL_CLOSE_BUTTON).kind, DlHitNone);
    const DlRect box = DL_LINK_BOX;
    const DlRect yes = DL_LINK_YES, no = DL_LINK_NO;
    FC_EXPECT(dl_rect_contains(box, yes.x, yes.y + yes.h - 1));
    FC_EXPECT(no.x + no.w <= yes.x);
}

static const FcTestCase k_frame[] = {
    FC_CASE(link_page_texts_and_hits),
    FC_CASE(frame_geometry), FC_CASE(big_buttons),   FC_CASE(hit_sys_page),
    FC_CASE(lock_options_and_settings_hits), FC_CASE(settings_items_and_pages),
    FC_CASE(option_labels_and_summaries), FC_CASE(hit_big_buttons_follow_mask),
    FC_CASE(hit_time_page), FC_CASE(hit_password_page),
};
static const FcTestCase k_keyboard[] = {
    FC_CASE(kb_letters_layout), FC_CASE(kb_symbols_layout), FC_CASE(kb_typing_and_shift),
    FC_CASE(kb_symbols_and_mode), FC_CASE(kb_max_64_bytes_and_hidden),
};
static const FcTestCase k_time[] = {
    FC_CASE(time_leap_and_days), FC_CASE(time_init), FC_CASE(time_step_wraps_and_corrects_day),
    FC_CASE(time_unix_round_trip),
};
static const FcTestCase k_values[] = {
    FC_CASE(fmt_sizes), FC_CASE(fmt_system), FC_CASE(fmt_card), FC_CASE(fmt_network),
};

const FcTestSuite desktop_suite_frame = FC_SUITE("frame", k_frame);
const FcTestSuite desktop_suite_keyboard = FC_SUITE("keyboard", k_keyboard);
const FcTestSuite desktop_suite_time = FC_SUITE("time", k_time);
const FcTestSuite desktop_suite_values = FC_SUITE("values", k_values);
