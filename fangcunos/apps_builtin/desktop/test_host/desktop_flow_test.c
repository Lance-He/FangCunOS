/*
 * Desktop flow tests: boot screen, home, menu, notice, app launch and the M2.2
 * sub-pages (system, card, network, scan, password keyboard, time) against the
 * fake services in desktop_fakes.c. They check the refresh policy of M2 spec §2 and
 * §8 (which refresh, which area) and the state changes behind each event.
 *
 * desktop.c is included so its static event handler can be driven directly
 * (desktop_run() never returns).
 */
#include "../desktop.c"

#include "desktop_fakes.h"
#include "fc_test.h"

static Desktop* begin(int apps) {
    fake_reset();
    fake_set_apps(apps, -1);
    desktop_begin(&s_desk);
    return &s_desk;
}

static void send(Desktop* d, uint8_t type) {
    const FcEvent ev = { .type = type };
    on_event(d, &ev);
}

static void back(Desktop* d) {
    send(d, FcEventBack);
}

static void key(Desktop* d, uint8_t k) {
    const FcEvent ev = { .type = FcEventKeyShort, .key = k };
    on_event(d, &ev);
}

static void tap(Desktop* d, int x, int y) {
    FcEvent ev = { .type = FcEventTouchDown, .x = (int16_t)x, .y = (int16_t)y };
    on_event(d, &ev);
    ev.type = FcEventTouchUp;
    on_event(d, &ev);
}

static void tap_rect(Desktop* d, DlRect r) {
    tap(d, r.x + r.w / 2, r.y + r.h / 2);
}

static bool same_rect(DlRect a, DlRect b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

/// 2026-12-16: a home status change refreshes each changed block on its own area
/// (Page), in the order tiles, subtitle, bar; never the whole screen.
static bool page_updates_are(const DlRect* rects, int n) {
    if (fake.update_count != n) return false;
    for (int i = 0; i < n; i++) {
        if (fake.updates[i].mode != FcRefreshPage || !fake.updates[i].has_area) return false;
        if (!same_rect(fake.updates[i].area, rects[i])) return false;
    }
    return true;
}

static int pix(int x, int y) {
    return fc_canvas_get_pixel(fc_gui_desktop_canvas(), x, y);
}

static void open_menu(Desktop* d) {
    tap_rect(d, dl_tile_rect(DlTileApps));
}

static void open_settings(Desktop* d) {
    tap_rect(d, dl_tile_rect(DlTileSettings));
}

/// On the settings view: show group page `top` (from the top menu or another group page).
static void settings_open_group(Desktop* d, int top) {
    if (d->view == DlViewSettings && d->set_group == top) return;
    if (d->view == DlViewSettings && d->set_group >= 0) back(d);
    tap_rect(d, dl_settings_row(top));
}

/// On the settings view: the row that opens settings `item`, after going to the page
/// that shows it (its group page, or the top menu for 系统信息 / 声音).
static DlRect settings_item_row(Desktop* d, int item) {
    int slot = 0;
    const int top = dl_settings_item_top(item, &slot);
    if (dl_settings_top_is_group(top)) {
        settings_open_group(d, top);
        return dl_settings_row(slot);
    }
    if (d->view == DlViewSettings && d->set_group >= 0) back(d);
    return dl_settings_row(top);
}

static void open_sys(Desktop* d) {
    open_settings(d);
    tap_rect(d, settings_item_row(d, DlSetSys));
}

static void open_net(Desktop* d) {
    open_settings(d);
    tap_rect(d, settings_item_row(d, DlSetNet));
}

static void open_time(Desktop* d) {
    open_settings(d);
    tap_rect(d, settings_item_row(d, DlSetTime));
}

/* ---- boot screen ---- */

FC_TEST(boot_one_full_then_fast_bar) {
    fake_reset();
    boot_screen_begin();
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshFull);
    FC_EXPECT(fake_drew("方寸"));
    FC_EXPECT(fake_drew("小纸 Pico"));
    FC_EXPECT(fake_drew("FangCunOS 0.2"));
    FcCanvas* c = fc_gui_desktop_canvas();
    const DlRect f1 = dl_boot_bar_fill(1);
    const DlRect f5 = dl_boot_bar_fill(5);
    FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, f1.x + f1.w / 2, f1.y + f1.h / 2), 0);    // stage 1 filled
    FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, f5.x + f5.w - 4, f5.y + f5.h / 2), 15); // end still empty
    FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, DL_BOOT_BAR_X, DL_BOOT_BAR_Y + 12), 0);  // outline
    for (int st = BootStageStorage; st <= BootStageDesktop; st++) boot_screen_step((BootStage)st);
    FC_REQUIRE(fake.update_count == 5);
    for (int i = 1; i < 5; i++) {
        const DlRect fk = dl_boot_bar_fill(i + 1);
        FC_EXPECT_EQ_INT(fake.updates[i].mode, FcRefreshFast);
        FC_EXPECT(fake.updates[i].has_area);
        FC_EXPECT(same_rect(fake.updates[i].area, DL_BOOT_BAR_AREA));
        FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, fk.x + fk.w - 2, fk.y + fk.h / 2), 0);
    }
    boot_screen_step((BootStage)9);
    FC_EXPECT_EQ_INT(fake.update_count, 5);
}

/* ---- home ---- */

FC_TEST(home_first_entry_is_full) {
    begin(3);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshFull);
    FC_EXPECT(fake_drew("14:05"));
    FC_EXPECT(fake_drew("12月15日 星期二"));
    FC_EXPECT(fake_drew("设置"));
    FC_EXPECT(fake_drew("系统正常"));
    FC_EXPECT(fake_drew("59.6 GB"));
    FC_EXPECT(fake_drew("TF 卡"));
    FC_EXPECT(fake_drew("3"));
    FC_EXPECT(fake_drew("应用"));
    FC_EXPECT(fake_drew("87%"));                 // status bar, right
    FC_EXPECT(fake_drew("TF 卡已挂载 · 3 个应用"));
    FC_EXPECT(!fake_drew("左键返回 · 中键桌面 · 长按清残影"));
    FC_EXPECT(!fake_drew("电量"));
    FC_EXPECT(fake_drew("网络"));
    FC_EXPECT(fake_drew("未连接"));
    // Icons are drawn with primitives: gear centre is white, ring is black; apps grid cell is black;
    // right-edge tactile key notch has black cap, white ridge, and light-gray echo.
    FcCanvas* c = fc_gui_desktop_canvas();
    const DlRect apps_icon = dl_tile_icon(DlTileApps);
    const DlRect c0 = dl_apps_icon_cell(apps_icon, 0);
    FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, c0.x + c0.w / 2, c0.y + c0.h / 2), 0);
    const DlRect gear_icon = dl_tile_icon(DlTileSettings);
    const int gcx = gear_icon.x + gear_icon.w / 2;
    const int gcy = gear_icon.y + gear_icon.h / 2;
    FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, gcx, gcy), 15);
    FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, gcx + 14, gcy), 0);
    FC_EXPECT_EQ_INT(pix(DL_SIDE_NOTCH_X + 2, DL_SIDE_NOTCH_Y + 20), 0);
    FC_EXPECT_EQ_INT(pix(DL_SIDE_NOTCH_RIDGE_X, DL_SIDE_NOTCH_RIDGE_Y + 5), 15);
    FC_EXPECT_EQ_INT(pix(DL_SIDE_NOTCH_ECHO_X, DL_SIDE_NOTCH_ECHO_Y + 5), DL_SIDE_NOTCH_ECHO_GRAY);
    // Disconnected Wi-Fi icon in top-left status bar has a diagonal slash at top-left corner.
    const int title_w = fc_text_width(DL_BAR_TITLE_SIZE, FcFontBold, "FangCunOS");
    const DlRect wbox = dl_bar_wifi(title_w);
    FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, wbox.x + 3, wbox.y + 2), 0);
    const DlBarBattery b = dl_bar_battery(fc_text_width(DL_BAR_TEXT_SIZE, FcFontRegular, "87%"), true, 87);
    FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, b.fill.x + 1, b.fill.y + 1), 0);
    FC_EXPECT_EQ_INT(pix(b.fill.x + b.fill.w + 1, b.fill.y + 1), 15);
}

FC_TEST(home_no_card_and_no_time) {
    fake_reset();
    fake.status.card_present = false;
    fake.status.card_mounted = false;
    fake.status.time_valid = false;
    fake.status.charging = true;
    fake_set_apps(3, -1);
    desktop_begin(&s_desk);
    FC_EXPECT(fake_drew("无卡"));
    FC_EXPECT(fake_drew("TF 卡"));
    FC_EXPECT(fake_drew("—"));
    FC_EXPECT(fake_drew("FangCunOS"));
    FC_EXPECT(strcmp(s_desk.clock_time, "FangCunOS") == 0);   // the big clock line, not cut to 7 chars
    FC_EXPECT(!fake_drew("FangCun"));
    FC_EXPECT(fake_drew("时间未设置"));
    FC_EXPECT(!fake_drew("时间未设置，点此设置"));
    FC_EXPECT(fake_drew("87%+"));
    // Clock is no longer clickable on home.
    fake_clear_log();
    tap(&s_desk, 342, 300);
    FC_EXPECT_EQ_INT(s_desk.view, DlViewHome);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
}

FC_TEST(minute_refreshes_clock_only_when_changed) {
    Desktop* d = begin(3);
    fake_clear_log();
    send(d, FcSysEventMinute);                 // same minute: nothing
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    fake.status.unix_sec += 60;
    send(d, FcSysEventMinute);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshFast);
    FC_EXPECT(same_rect(fake.updates[0].area, DL_CLOCK_AREA));
    FC_EXPECT(fake_drew("14:06"));
    FC_EXPECT(!fake_drew("应用"));             // only the clock was redrawn
}

FC_TEST(minute_validity_change_is_page) {
    Desktop* d = begin(3);
    fake.status.time_valid = false;
    fake_clear_log();
    send(d, FcSysEventMinute);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
}

FC_TEST(resume_only_redraws_when_time_moved) {
    Desktop* d = begin(3);
    fake_clear_log();
    send(d, FcSysEventResume);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    fake.status.unix_sec += 3600;
    send(d, FcSysEventResume);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshFast);
}

FC_TEST(status_change_is_page_and_noop_is_skipped) {
    Desktop* d = begin(3);
    fake_clear_log();
    send(d, FcSysEventStatus);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    fake.status.battery_percent = 86;
    send(d, FcSysEventStatus);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    FC_EXPECT(fake.updates[0].has_area);
    FC_EXPECT(same_rect(fake.updates[0].area, DL_BAR_AREA));
    FC_EXPECT(fake_drew("86%"));
    FC_EXPECT(!fake_drew("应用"));             // only the status bar was redrawn
    FC_EXPECT(!fake_drew("14:05"));
}

FC_TEST(status_tiles_follow_card_and_charge) {
    Desktop* d = begin(3);
    fake.status.charging = true;
    fake_clear_log();
    send(d, FcSysEventStatus);
    FC_EXPECT(fake_drew("87%+"));
    fake.status.card_mounted = false;
    fake.status.card_needs_format = true;
    fake_clear_log();
    send(d, FcSysEventStatus);
    FC_EXPECT(fake_drew("格式不符"));
    FC_EXPECT(fake_drew("—"));
    FC_EXPECT(!fake_drew("87%+"));             // the bar did not change
    const DlRect tiles_then_sub[] = { DL_TILE_ROW_AREA, DL_HOME_SUB_AREA };
    FC_EXPECT(page_updates_are(tiles_then_sub, 2));
    fake.status.battery_percent = 50;           // tiles and bar change: one local Page each
    fake.healthy = false;
    fake_clear_log();
    send(d, FcSysEventStatus);
    FC_EXPECT(fake_drew("系统异常"));
    FC_EXPECT(fake_drew("50%+"));
    const DlRect tiles_then_bar[] = { DL_TILE_ROW_AREA, DL_BAR_AREA };
    FC_EXPECT(page_updates_are(tiles_then_bar, 2));
}

FC_TEST(apps_changed_on_home_counts_runnable_only) {
    Desktop* d = begin(3);
    fake_set_apps(5, 1);                         // 5 apps, one cannot run
    fake.generation++;
    fake_clear_log();
    send(d, FcSysEventAppsChanged);
    const DlRect tiles_then_sub[] = { DL_TILE_ROW_AREA, DL_HOME_SUB_AREA };
    FC_EXPECT(page_updates_are(tiles_then_sub, 2));
    FC_EXPECT(fake_drew("4"));
    fake_clear_log();
    send(d, FcSysEventAppsChanged);             // same list again: nothing visible changes
    FC_EXPECT_EQ_INT(fake.update_count, 0);
}

FC_TEST(status_under_notice_redraws_both) {
    Desktop* d = begin(3);
    snprintf(fake.notice, sizeof fake.notice, "提示内容");
    send(d, FcSysEventNotice);
    fake.status.battery_percent = 40;
    fake_clear_log();
    send(d, FcSysEventStatus);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    FC_EXPECT(same_rect(fake.updates[0].area, DL_BAR_AREA));   // the box does not reach the bar
    FC_EXPECT(fake_drew("40%"));
    FC_EXPECT(d->notice_open);
}

FC_TEST(status_on_menu_only_when_card_changes) {
    Desktop* d = begin(3);
    open_menu(d);
    fake.status.battery_percent = 40;
    fake_clear_log();
    send(d, FcSysEventStatus);                  // the bar is on every page: bar only
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT(same_rect(fake.updates[0].area, DL_BAR_AREA));
    FC_EXPECT(!fake_drew("应用00"));
    fake_clear_log();
    fake.status.card_mounted = false;
    send(d, FcSysEventStatus);                  // card state changed: list / empty text
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    FC_EXPECT(fake_drew("无法读取 TF 卡"));
}

FC_TEST(home_key_on_home_does_nothing) {
    Desktop* d = begin(3);
    fake_clear_log();
    send(d, FcSysEventHome);
    key(d, FcKeyLeft);
    key(d, FcKeyRight);
    tap(d, 342, 800);                            // empty space
    tap(d, 20, 30);                              // the status bar does nothing on home
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

/* ---- menu ---- */

FC_TEST(menu_open_inverts_tile_then_page) {
    Desktop* d = begin(3);
    fake_clear_log();
    open_menu(d);
    FC_REQUIRE(fake.update_count == 2);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FAKE_REFRESH_FEEDBACK);
    FC_EXPECT(same_rect(fake.updates[0].area, dl_tile_rect(DlTileApps)));
    FC_EXPECT_EQ_INT(fake.updates[1].mode, FcRefreshPage);
    FC_EXPECT_EQ_INT(d->view, DlViewMenu);
    FC_EXPECT(fake_drew("应用 (3)"));
    FC_EXPECT(fake_drew("应用00"));
    FC_EXPECT(fake_drew("1.0.2 · com.test.app02"));
    FC_EXPECT(!fake_drew("1 / 1"));             // one page: no footer (M2.2 §4.1)
    FC_EXPECT(!fake_drew("下一页"));
    FC_EXPECT(fake_drew("返回"));               // M2.3: "关闭" became "返回"
    FC_EXPECT(!fake_drew("应"));               // no first-letter placeholder any more (M2.1)
}

FC_TEST(touch_moved_off_button_does_nothing) {
    Desktop* d = begin(3);
    const DlRect t0 = dl_tile_rect(0);
    const int before = pix(t0.x + 4, t0.y + 4);
    fake_clear_log();
    FcEvent ev = { .type = FcEventTouchDown, .x = 100, .y = 1050 };   // tile 0
    on_event(d, &ev);
    // 0.6.4: the press shows its feedback at once (follow refresh, tile only).
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FAKE_REFRESH_FEEDBACK);
    FC_EXPECT(same_rect(fake.updates[0].area, t0));
    FC_EXPECT(pix(t0.x + 4, t0.y + 4) != before);
    ev.type = FcEventTouchUp;
    ev.y = 800;
    on_event(d, &ev);
    // Moved off: nothing happens, the tile is put back (Page on the tile only).
    FC_REQUIRE(fake.update_count == 2);
    FC_EXPECT_EQ_INT(fake.updates[1].mode, FcRefreshPage);
    FC_EXPECT(same_rect(fake.updates[1].area, t0));
    FC_EXPECT_EQ_INT(pix(t0.x + 4, t0.y + 4), before);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

FC_TEST(menu_paging_keys_and_buttons) {
    Desktop* d = begin(7);
    open_menu(d);
    fake_clear_log();
    key(d, FcKeyRight);                         // M2.3: keys never turn pages
    tap_rect(d, DL_PREV_BUTTON);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    tap_rect(d, DL_NEXT_BUTTON);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    FC_EXPECT_EQ_INT(d->page, 1);
    FC_EXPECT(fake_drew("2 / 2"));
    FC_EXPECT(fake_drew("应用06"));
    FC_EXPECT(!fake_drew("应用05"));
    fake_clear_log();
    tap_rect(d, DL_NEXT_BUTTON);                 // last page: no reaction
    key(d, FcKeyRight);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    tap_rect(d, DL_PREV_BUTTON);
    FC_EXPECT_EQ_INT(d->page, 0);
    FC_EXPECT_EQ_INT(fake.update_count, 1);
}

FC_TEST(menu_close_by_button_bar_and_home_key) {
    Desktop* d = begin(3);
    open_menu(d);
    fake_clear_log();
    tap_rect(d, DL_CLOSE_BUTTON);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);   // back home: Page (M2.1)

    open_menu(d);
    fake_clear_log();
    tap(d, 600, 30);                             // right side of status bar does not jump home
    FC_EXPECT_EQ_INT(d->view, DlViewMenu);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    tap(d, 20, 30);                              // left brand area of status bar jumps home
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);

    open_menu(d);
    fake_clear_log();
    send(d, FcSysEventHome);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);

    fake_clear_log();                            // middle key on the bare home page
    send(d, FcSysEventHome);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
}

FC_TEST(menu_empty_states) {
    Desktop* d = begin(0);
    open_menu(d);
    FC_EXPECT(fake_drew("没有找到应用"));
    FC_EXPECT(fake_drew("把应用放到 TF 卡的 /FangCun/apps/ 目录"));
    tap(d, 300, 300);                            // empty list: no rows to hit
    FC_EXPECT_EQ_INT(fake.launch_calls, 0);
    fake.status.card_mounted = false;
    fake.status.card_present = false;
    fake_clear_log();
    send(d, FcSysEventAppsChanged);
    FC_EXPECT(fake_drew("未插入 TF 卡"));
    fake.status.card_present = true;
    fake.status.card_needs_format = true;
    fake_clear_log();
    send(d, FcSysEventStatus);
    FC_EXPECT(fake_drew("TF 卡需要 FAT32 格式"));
}

FC_TEST(apps_changed_while_menu_open_clamps_page) {
    Desktop* d = begin(13);
    open_menu(d);
    tap_rect(d, DL_NEXT_BUTTON);
    tap_rect(d, DL_NEXT_BUTTON);
    FC_EXPECT_EQ_INT(d->page, 2);
    fake.app_count = 4;
    fake.generation++;
    fake_clear_log();
    send(d, FcSysEventAppsChanged);
    FC_EXPECT_EQ_INT(d->page, 0);
    FC_EXPECT_EQ_INT(fake.update_count, 1);
    FC_EXPECT(fake_drew("应用03"));
    FC_EXPECT(!fake_drew("上一页"));
}

/* ---- launch ---- */

FC_TEST(launch_inverts_row_fast_then_waits_for_exit) {
    Desktop* d = begin(3);
    open_menu(d);
    fake_clear_log();
    const DlRect row1 = dl_menu_row(1);
    tap_rect(d, row1);
    FC_EXPECT_EQ_INT(fake.launch_calls, 1);
    FC_EXPECT_EQ_INT(fake.launched_index, 1);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FAKE_REFRESH_FEEDBACK);
    const DlRect band = { 0, row1.y, DL_SCREEN_W, row1.h - DL_ROW_RULE_H };
    FC_EXPECT(same_rect(fake.updates[0].area, band));
    FC_EXPECT(d->app_running);

    // While the app runs the desktop draws nothing.
    fake.status.battery_percent = 50;
    fake.status.unix_sec += 120;
    send(d, FcSysEventStatus);
    send(d, FcSysEventMinute);
    send(d, FcSysEventAppsChanged);
    tap(d, 100, 950);
    FC_EXPECT_EQ_INT(fake.update_count, 1);

    fake.running = false;
    send(d, FcSysEventAppExited);
    FC_EXPECT(!d->app_running);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    FC_REQUIRE(fake.update_count == 2);
    FC_EXPECT_EQ_INT(fake.updates[1].mode, FcRefreshPage);    // app exit: Page (M2.1)
    FC_EXPECT(fake_drew("50%"));
    FC_EXPECT(fake_drew("14:07"));
}

FC_TEST(launch_on_second_page_uses_list_index) {
    Desktop* d = begin(8);
    open_menu(d);
    tap_rect(d, DL_NEXT_BUTTON);
    tap_rect(d, dl_menu_row(1));
    FC_EXPECT_EQ_INT(fake.launched_index, 7);
}

FC_TEST(launch_failure_shows_notice) {
    Desktop* d = begin(3);
    open_menu(d);
    snprintf(fake.launch_fail_reason, sizeof fake.launch_fail_reason, "缺少接口 esp_restart");
    fake_clear_log();
    const DlRect row0 = dl_menu_row(0);
    tap_rect(d, row0);
    FC_EXPECT(!d->app_running);
    FC_EXPECT(d->notice_open);
    FC_REQUIRE(fake.update_count == 2);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FAKE_REFRESH_FEEDBACK);
    FC_EXPECT_EQ_INT(fake.updates[1].mode, FcRefreshPage);
    FC_EXPECT(fake_drew("无法打开"));
    FC_EXPECT(fake_drew("缺少接口 esp_restart"));
    // The row is no longer inverted: its background is white again.
    const int px = fc_canvas_get_pixel(fc_gui_desktop_canvas(), 650, row0.y + 4);
    FC_EXPECT_EQ_INT(px, 15);

    // Only "确定" reacts while the notice is open.
    fake_clear_log();
    tap_rect(d, DL_CLOSE_BUTTON);
    tap_rect(d, DL_NEXT_BUTTON);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    tap_rect(d, DL_NOTICE_OK);
    FC_EXPECT(!d->notice_open);
    FC_EXPECT_EQ_INT(d->view, DlViewMenu);       // back to the menu
    FC_EXPECT_EQ_INT(fake.update_count, 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
}

FC_TEST(unrunnable_app_shows_reason) {
    fake_reset();
    fake_set_apps(3, 2);
    desktop_begin(&s_desk);
    Desktop* d = &s_desk;
    open_menu(d);
    FC_EXPECT(fake_drew("不是本机型"));
    fake_clear_log();
    tap_rect(d, dl_menu_row(2));
    FC_EXPECT_EQ_INT(fake.launch_calls, 0);
    FC_EXPECT(d->notice_open);
    FC_EXPECT(fake_drew("应用02"));
    FC_EXPECT(fake_drew("不是本机型"));
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    back(d);                                      // left key closes the notice, menu stays
    FC_EXPECT(!d->notice_open);
    FC_EXPECT_EQ_INT(d->view, DlViewMenu);
}

/* ---- notices ---- */

FC_TEST(boot_notice_is_part_of_first_full) {
    fake_reset();
    fake_set_apps(3, -1);
    snprintf(fake.notice, sizeof fake.notice, "画板 未响应，系统已重启");
    desktop_begin(&s_desk);
    FC_EXPECT(s_desk.notice_open);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshFull);
    FC_EXPECT(fake_drew("画板 未响应，系统已重启"));
    FC_EXPECT(fake_drew("确定"));
}

FC_TEST(notice_event_on_home_is_page) {
    Desktop* d = begin(3);
    snprintf(fake.notice, sizeof fake.notice, "你好 异常退出");
    fake_clear_log();
    send(d, FcSysEventNotice);
    FC_EXPECT(d->notice_open);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    FC_EXPECT(fake_drew("提示"));
    // Clock ticks under an open notice wait until it closes.
    fake.status.unix_sec += 60;
    fake_clear_log();
    send(d, FcSysEventMinute);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    tap_rect(d, DL_NOTICE_OK);
    FC_EXPECT(fake_drew("14:06"));
}

FC_TEST(notice_while_app_runs_waits_for_exit) {
    Desktop* d = begin(3);
    open_menu(d);
    tap_rect(d, dl_menu_row(0));
    FC_REQUIRE(d->app_running);
    snprintf(fake.notice, sizeof fake.notice, "卡已拔出");
    fake_clear_log();
    send(d, FcSysEventNotice);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    fake.running = false;
    send(d, FcSysEventAppExited);
    FC_EXPECT(d->notice_open);
    FC_REQUIRE(fake.update_count == 1);           // home and notice in one Page
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    FC_EXPECT(fake_drew("卡已拔出"));
}

FC_TEST(second_notice_waits_for_first) {
    Desktop* d = begin(3);
    snprintf(fake.notice, sizeof fake.notice, "第一条");
    send(d, FcSysEventNotice);
    snprintf(fake.notice, sizeof fake.notice, "第二条");
    send(d, FcSysEventNotice);
    FC_EXPECT(strcmp(d->notice_body, "第一条") == 0);
    fake_clear_log();
    tap_rect(d, DL_NOTICE_OK);
    FC_EXPECT(d->notice_open);
    FC_EXPECT(strcmp(d->notice_body, "第二条") == 0);
    tap_rect(d, DL_NOTICE_OK);
    FC_EXPECT(!d->notice_open);
}

FC_TEST(started_while_app_running_draws_nothing) {
    fake_reset();
    fake.running = true;
    desktop_begin(&s_desk);
    FC_EXPECT(s_desk.app_running);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
}

/* ---- default icon (M2.1 §3.4) ---- */

/* Black / white probes at fixed points of the default icon in the 96 x 96 area `r`. */
static int default_icon_misses(DlRect r) {
    FcCanvas* c = fc_gui_desktop_canvas();
    const int black[][2] = { { 8, 48 },    // outer square, left side
                             { 48, 34 },   // title bar
                             { 23, 60 },   // window, left side
                             { 34, 49 },   // first line
                             { 34, 59 } }; // second line
    const int white[][2] = { { 48, 20 },   // between outer square and window
                             { 64, 59 },   // right of the short line
                             { 50, 64 } }; // below the lines, above the bottom border
    int miss = 0;
    for (size_t i = 0; i < sizeof black / sizeof black[0]; i++) {
        if (fc_canvas_get_pixel(c, r.x + black[i][0], r.y + black[i][1]) != 0) miss++;
    }
    for (size_t i = 0; i < sizeof white / sizeof white[0]; i++) {
        if (fc_canvas_get_pixel(c, r.x + white[i][0], r.y + white[i][1]) != 15) miss++;
    }
    return miss;
}

FC_TEST(default_icon_when_no_icon) {
    Desktop* d = begin(2);
    open_menu(d);
    FC_EXPECT_EQ_INT(fake.icon_loads, 0);        // has_icon false: not even tried
    FC_EXPECT_EQ_INT(fake.icons_drawn, 0);
    FC_EXPECT_EQ_INT(default_icon_misses(dl_menu_row_icon(0)), 0);
    FC_EXPECT_EQ_INT(default_icon_misses(dl_menu_row_icon(1)), 0);
}

FC_TEST(default_icon_when_load_fails) {
    // Bad CRC, unreadable file, ...: fc_apps_load_icon() returns an error.
    Desktop* d = begin(2);
    fake.apps[0].has_icon = true;
    fake.icon_load_ok = false;
    open_menu(d);
    FC_EXPECT_EQ_INT(fake.icon_loads, 1);
    FC_EXPECT_EQ_INT(fake.icons_drawn, 0);
    FC_EXPECT_EQ_INT(default_icon_misses(dl_menu_row_icon(0)), 0);
}

FC_TEST(bitmap_icon_when_load_works) {
    Desktop* d = begin(2);
    fake.apps[1].has_icon = true;
    fake.icon_load_ok = true;
    open_menu(d);
    FC_EXPECT_EQ_INT(fake.icons_drawn, 1);       // row 1: bitmap
    FC_EXPECT(default_icon_misses(dl_menu_row_icon(1)) > 0);
    FC_EXPECT_EQ_INT(default_icon_misses(dl_menu_row_icon(0)), 0);   // row 0: default
}

/* ---- M2.2: sub-pages ---- */

static DlRect kb_key(DlKbLayout layout, DlKeyKind kind, char ch) {
    DlKey keys[DL_KB_MAX_KEYS];
    const int n = dl_kb_layout(layout, keys, DL_KB_MAX_KEYS);
    for (int i = 0; i < n; i++) {
        if (keys[i].kind == kind && (kind != DlKeyChar || keys[i].ch == ch)) return keys[i].r;
    }
    return (DlRect){ 0, 0, 0, 0 };
}

static void tap_char(Desktop* d, char ch) {
    tap_rect(d, kb_key(d->kb.layout, DlKeyChar, ch));
}

/// Net event with the service now in `activity` / `result`.
static void net_event(Desktop* d, FcNetActivity activity, FcNetResult result) {
    fake.net.activity = activity;
    fake.net.last_result = result;
    send(d, FcSysEventNet);
}

static void save_network(const char* ssid) {
    fake_save_network(ssid);
}

static void connect_network(const char* ssid) {
    save_network(ssid);
    fake.net.connected = true;
}

/// Home -> settings -> network page -> scan list with `aps` results shown.
static Desktop* scan_list(void) {
    Desktop* d = begin(3);
    fake_add_ap("MyWiFi", -50, true);
    fake_add_ap("Cafe", -80, false);
    open_net(d);
    tap_rect(d, dl_big_button(DlViewNet, 0));
    net_event(d, FcNetIdle, FcNetResultNone);
    return d;
}

/// Scan list -> password page of "MyWiFi".
static Desktop* pass_page(void) {
    Desktop* d = scan_list();
    tap_rect(d, dl_menu_row(0));
    return d;
}

FC_TEST(settings_menu_and_lock_options) {
    Desktop* d = begin(3);
    fake_clear_log();
    open_settings(d);
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_REQUIRE(fake.update_count == 2);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FAKE_REFRESH_FEEDBACK);
    FC_EXPECT(same_rect(fake.updates[0].area, dl_tile_rect(DlTileSettings)));
    FC_EXPECT_EQ_INT(fake.updates[1].mode, FcRefreshPage);
    FC_EXPECT(fake_drew("设置"));
    FC_EXPECT(fake_drew("系统信息"));
    FC_EXPECT(fake_drew("网络与连接"));
    FC_EXPECT(fake_drew("锁屏与睡眠"));
    FC_EXPECT(fake_drew("5 分钟锁屏 · 5 分钟睡眠"));

    // Open lock screen settings and choose "30 秒" (row 0) and "永不锁屏" (row 5).
    settings_open_group(d, DlTopLock);
    FC_EXPECT(fake_drew("自动锁屏"));
    FC_EXPECT(fake_drew("5 分钟"));
    fake_clear_log();
    tap_rect(d, settings_item_row(d, DlSetLock));
    FC_EXPECT_EQ_INT(d->view, DlViewLock);
    FC_EXPECT(fake_drew("自动锁屏"));
    FC_EXPECT(fake_drew("30 秒"));
    FC_EXPECT(fake_drew("1 分钟"));
    FC_EXPECT(fake_drew("3 分钟"));
    FC_EXPECT(fake_drew("5 分钟"));
    FC_EXPECT(fake_drew("10 分钟"));
    FC_EXPECT(fake_drew("永不锁屏"));
    FC_EXPECT(fake_drew("当前"));
    tap_rect(d, dl_menu_row(0));
    FC_EXPECT_EQ_INT(fake.lock_timeout_sets, 1);
    FC_EXPECT_EQ_INT(fake.lock_timeout_sec, 30u);
    tap_rect(d, dl_menu_row(5));
    FC_EXPECT_EQ_INT(fake.lock_timeout_sets, 2);
    FC_EXPECT_EQ_INT(fake.lock_timeout_sec, 0u);
    back(d);
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, DlTopLock);
    FC_EXPECT(fake_drew("永不锁屏"));
}

FC_TEST(system_tile_opens_three_tabs) {
    Desktop* d = begin(3);
    open_settings(d);
    fake_clear_log();
    tap_rect(d, settings_item_row(d, DlSetSys));
    FC_EXPECT_EQ_INT(d->view, DlViewSys);
    FC_EXPECT_EQ_INT(fake.sys_reads, 1);
    FC_EXPECT(fake_drew("系统状态"));
    FC_EXPECT(fake_drew("刷新"));
    FC_EXPECT(fake_drew("运行"));
    FC_EXPECT(fake_drew("硬件"));
    FC_EXPECT(fake_drew("电源"));
    FC_EXPECT(fake_drew("FangCunOS 0.2"));
    FC_EXPECT(fake_drew("2026-12-15 20:30"));
    FC_EXPECT(fake_drew("2 小时 13 分"));
    FC_EXPECT(fake_drew("上电"));
    FC_EXPECT(fake_drew("—"));
    FC_EXPECT(!fake_drew("1 / 3"));                              // no paging footer
    FC_EXPECT(!fake_drew("下一页"));
    FC_EXPECT(fake_drew("87%"));                                // status bar on sub-pages
    fake_clear_log();
    tap_rect(d, dl_sys_tab(1));
    FC_EXPECT_EQ_INT(d->page, 1);
    FC_EXPECT_EQ_INT(fake.sys_reads, 2);
    FC_EXPECT(fake_drew("双核 240 MHz"));
    FC_EXPECT(fake_drew("E0470 · 684 × 1216 · 16 级灰"));
    FC_EXPECT(!fake_drew("2 / 3"));
    // Tapping the active tab again does nothing.
    fake_clear_log();
    tap_rect(d, dl_sys_tab(1));
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    // Switch to tab 2 ("电源").
    tap_rect(d, dl_sys_tab(2));
    FC_EXPECT_EQ_INT(d->page, 2);
    FC_EXPECT(fake_drew("安全门"));
    fake_clear_log();
    key(d, FcKeyRight);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    tap_rect(d, DL_BUTTON2);                                     // 刷新
    FC_EXPECT_EQ_INT(fake.sys_reads, 4);
    FC_REQUIRE(fake.update_count == 2);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FAKE_REFRESH_FEEDBACK);
    FC_EXPECT(same_rect(fake.updates[0].area, DL_BUTTON2));
    FC_EXPECT_EQ_INT(fake.updates[1].mode, FcRefreshPage);
    FC_EXPECT_EQ_INT(d->page, 2);
    fake_clear_log();
    send(d, FcSysEventHome);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
}

FC_TEST(card_page_and_speed_test) {
    Desktop* d = begin(3);
    tap_rect(d, dl_tile_rect(DlTileTf));
    FC_EXPECT_EQ_INT(d->view, DlViewCard);
    FC_EXPECT_EQ_INT(fake.card_reads, 1);
    FC_EXPECT(fake_drew("已挂载"));
    FC_EXPECT(fake_drew("SD64G"));
    FC_EXPECT(fake_drew("FAT32 · 簇 32 KB"));
    FC_EXPECT(fake_drew("59.6 GB"));
    FC_EXPECT(fake_drew("5 个 · 36 KB"));
    FC_EXPECT(fake_drew("6.8 KB"));
    FC_EXPECT(fake_drew("未测试"));
    FC_EXPECT(fake_drew("测试读写速度"));
    fake_clear_log();
    const DlRect speed = dl_big_button(DlViewCard, 0);
    tap_rect(d, speed);
    FC_EXPECT_EQ_INT(fake.speed_starts, 1);
    FC_REQUIRE(fake.update_count == 1);                         // the new text is the feedback
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshFast);
    FC_EXPECT(same_rect(fake.updates[0].area, speed));
    FC_EXPECT(fake_drew("测试中…"));
    fake_clear_log();
    tap_rect(d, speed);                                          // running: no reaction
    FC_EXPECT_EQ_INT(fake.speed_starts, 1);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    fake.speed = (FcCardSpeed){ .done = true, .err = ESP_OK, .write_kib_s = 3277, .read_kib_s = 8704 };
    send(d, FcSysEventCardTest);
    FC_EXPECT_EQ_INT(fake.card_reads, 2);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    FC_EXPECT(fake_drew("写 3.2 MB/s · 读 8.5 MB/s"));
    FC_EXPECT(!d->speed_running);
}

FC_TEST(card_page_without_card) {
    Desktop* d = begin(0);
    fake.card.mounted = false;
    fake.card.present = false;
    fake.status.card_mounted = false;
    fake.status.card_present = false;
    tap_rect(d, dl_tile_rect(DlTileTf));
    FC_EXPECT(fake_drew("未插卡"));
    FC_EXPECT(fake_drew("未插入 TF 卡"));
    FC_EXPECT(!fake_drew("卡名"));
    fake_clear_log();
    tap_rect(d, dl_big_button(DlViewCard, 0));
    FC_EXPECT_EQ_INT(fake.speed_starts, 0);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    fake.card.mounted = true;
    fake.card.present = true;
    fake.status.card_mounted = true;
    fake.status.card_present = true;
    send(d, FcSysEventStatus);
    FC_EXPECT_EQ_INT(fake.card_reads, 2);
    FC_EXPECT(fake_drew("SD64G"));
}

FC_TEST(net_page_buttons_follow_state) {
    Desktop* d = begin(3);
    open_net(d);
    FC_EXPECT_EQ_INT(d->view, DlViewNet);
    FC_EXPECT(fake_drew("网络设置"));
    FC_EXPECT(fake_drew("未连接"));
    FC_EXPECT(fake_drew("点击下方选择网络"));
    FC_EXPECT(fake_drew("选择网络"));
    FC_EXPECT(!fake_drew("立即对时"));
    FC_EXPECT(!fake_drew("手动设置时间"));
    FC_EXPECT(!fake_drew("忘记"));
    FC_EXPECT(!fake_drew("断开连接"));
    FC_EXPECT(fake_drew("自动连接"));
    FC_EXPECT(fake_drew("已保存的网络"));
    FC_EXPECT(fake_drew("还没有保存的网络"));
    fake_clear_log();
    tap_rect(d, dl_big_button(DlViewNet, 1));                    // not drawn
    tap_rect(d, dl_net_forget_button(0));                        // no saved network
    FC_EXPECT_EQ_INT(fake.update_count, 0);

    // Saved but disconnected: shows "连接网络" and the saved row with "忘记".
    save_network("MyWiFi");
    send(d, FcSysEventNet);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    FC_EXPECT(fake_drew("MyWiFi"));
    FC_EXPECT(fake_drew("连接网络"));
    FC_EXPECT(fake_drew("忘记"));

    // Tap "连接网络" -> reconnects; on completion shows connected + "断开连接".
    tap_rect(d, dl_big_button(DlViewNet, 1));
    FC_EXPECT_EQ_INT(fake.reconnect_calls, 1);
    fake.net.connected = true;
    fake_clear_log();
    net_event(d, FcNetIdle, FcNetResultOk);
    FC_EXPECT(d->notice_open);
    FC_EXPECT(fake_drew("已连接到 MyWiFi"));
    tap_rect(d, DL_NOTICE_OK);
    FC_EXPECT(fake_drew("已连接"));
    FC_EXPECT(fake_drew("断开连接"));

    // Tap "断开连接" -> disconnects.
    fake_clear_log();
    tap_rect(d, dl_big_button(DlViewNet, 1));
    FC_EXPECT_EQ_INT(fake.disconnect_calls, 1);
    FC_EXPECT(fake_drew("未连接"));

    fake_clear_log();
    send(d, FcSysEventNet);                                     // nothing changed
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    fake.net.available = false;
    send(d, FcSysEventNet);
    FC_EXPECT(fake_drew("不可用"));
    tap_rect(d, dl_big_button(DlViewNet, 0));
    FC_EXPECT_EQ_INT(fake.scan_starts, 0);
}

FC_TEST(forget_asks_first) {
    Desktop* d = begin(3);
    save_network("MyWiFi");
    open_net(d);
    tap_rect(d, dl_net_forget_button(0));
    FC_EXPECT(d->notice_open && d->notice_cancel);
    FC_EXPECT(fake_drew("取消"));
    tap_rect(d, DL_NOTICE_CANCEL);
    FC_EXPECT(!d->notice_open);
    FC_EXPECT_EQ_INT(fake.forget_calls, 0);
    tap_rect(d, dl_net_forget_button(0));
    back(d);                                                      // left key = 取消
    FC_EXPECT_EQ_INT(fake.forget_calls, 0);
    FC_EXPECT_EQ_INT(d->view, DlViewNet);
    tap_rect(d, dl_net_forget_button(0));
    fake_clear_log();
    tap_rect(d, DL_NOTICE_OK2);
    FC_EXPECT_EQ_INT(fake.forget_calls, 1);
    FC_EXPECT(strcmp(fake.forgot_ssid, "MyWiFi") == 0);
    FC_EXPECT(!d->notice_open);
    FC_EXPECT_EQ_INT(d->view, DlViewNet);
    FC_EXPECT(fake_drew("还没有保存的网络"));
}

FC_TEST(scan_list_shows_networks) {
    Desktop* d = begin(3);
    save_network("MyWiFi");
    fake_add_ap("MyWiFi", -50, true);
    fake_add_ap("Cafe", -80, false);
    open_net(d);
    fake_clear_log();
    tap_rect(d, dl_big_button(DlViewNet, 0));
    FC_EXPECT_EQ_INT(d->view, DlViewScan);
    FC_EXPECT_EQ_INT(fake.scan_starts, 1);
    FC_EXPECT(fake_drew("正在扫描…"));
    FC_EXPECT(fake_drew("重新扫描"));
    fake_clear_log();
    tap_rect(d, DL_BUTTON2);                                      // disabled while scanning
    tap_rect(d, dl_menu_row(0));
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    net_event(d, FcNetIdle, FcNetResultNone);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    FC_EXPECT(fake_drew("MyWiFi"));
    FC_EXPECT(fake_drew("已保存 · 信号 强 · 加密"));
    FC_EXPECT(fake_drew("Cafe"));
    FC_EXPECT(fake_drew("信号 弱 · 开放"));
    const DlSignalIcon s0 = dl_signal_icon(dl_scan_row_signal(0), true);
    const DlSignalIcon s1 = dl_signal_icon(dl_scan_row_signal(1), true);
    FC_EXPECT_EQ_INT(pix(s0.bars[3].x + 2, s0.bars[3].y + 10), 0);
    FC_EXPECT_EQ_INT(pix(s1.bars[1].x + 2, s1.bars[1].y + 5), 0);
    FC_EXPECT_EQ_INT(pix(s1.bars[3].x + 2, s1.bars[3].y + 10), 15);
    tap_rect(d, DL_BUTTON2);
    FC_EXPECT_EQ_INT(fake.scan_starts, 2);
    FC_EXPECT_EQ_INT(d->scan, ScanRunning);
}

FC_TEST(scan_empty_and_failed) {
    Desktop* d = begin(3);
    open_net(d);
    tap_rect(d, dl_big_button(DlViewNet, 0));
    fake_clear_log();
    net_event(d, FcNetIdle, FcNetResultNone);
    FC_EXPECT(fake_drew("没有找到网络"));
    FC_EXPECT(fake_drew("点 “重新扫描” 再试一次"));
    fake.scan_err = ESP_ERR_NOT_FINISHED;
    fake_clear_log();
    tap_rect(d, DL_BUTTON2);
    FC_EXPECT(fake_drew("无法扫描"));
    send(d, FcSysEventHome);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

FC_TEST(open_network_connects_directly) {
    Desktop* d = scan_list();
    fake_clear_log();
    tap_rect(d, dl_menu_row(1));                                  // Cafe, open
    FC_EXPECT_EQ_INT(fake.connect_calls, 1);
    FC_EXPECT(strcmp(fake.connect_ssid, "Cafe") == 0);
    FC_EXPECT(strcmp(fake.connect_pass, "") == 0);
    FC_EXPECT_EQ_INT(d->view, DlViewPass);
    FC_EXPECT(fake_drew("正在连接 Cafe…"));
    FC_EXPECT(fake_drew("连接网络"));
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FAKE_REFRESH_FEEDBACK);      // row feedback
    fake_clear_log();
    net_event(d, FcNetIdle, FcNetResultNotFound);
    FC_EXPECT_EQ_INT(d->view, DlViewScan);
    FC_EXPECT(d->notice_open);
    FC_EXPECT(fake_drew("无法连接"));
    FC_EXPECT(fake_drew("找不到这个网络"));
}

FC_TEST(password_keyboard_flow) {
    Desktop* d = pass_page();
    FC_EXPECT_EQ_INT(d->view, DlViewPass);
    FC_EXPECT(fake_drew("输入密码"));
    FC_EXPECT(fake_drew("MyWiFi"));
    FC_EXPECT(fake_drew("显示"));
    FC_EXPECT(fake_drew("连接"));
    FC_EXPECT_EQ_INT(fake.connect_calls, 0);
    fake_clear_log();
    tap_rect(d, kb_key(DlKbLetters, DlKeyConnect, 0));
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    const DlRect a = kb_key(DlKbLetters, DlKeyChar, 'a');
    tap_rect(d, a);
    FC_REQUIRE(fake.update_count == 2);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FAKE_REFRESH_FEEDBACK);
    FC_EXPECT(same_rect(fake.updates[0].area, a));
    FC_EXPECT_EQ_INT(fake.updates[1].mode, FcRefreshPage);
    fake_clear_log();
    const DlRect b = kb_key(DlKbLetters, DlKeyChar, 'b');
    tap_rect(d, b);
    FC_REQUIRE(fake.update_count == 2);
    FC_EXPECT_EQ_INT(fake.updates[1].mode, FcRefreshFast);
    FC_EXPECT(same_rect(fake.updates[1].area, desktop_union(b, DL_PASS_BOX)));
    FC_EXPECT(fake_drew("ab"));
    FcCanvas* c = fc_gui_desktop_canvas();
    FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, b.x + 6, b.y + 6), 15);
    fake_clear_log();
    const DlRect shift = kb_key(DlKbLetters, DlKeyShift, 0);
    tap_rect(d, shift);
    FC_EXPECT_EQ_INT(fake.updates[1].mode, FcRefreshFast);
    FC_EXPECT(same_rect(fake.updates[1].area, DL_KB_AREA));
    FC_EXPECT(fake_drew("Q"));
    tap_char(d, 'c');
    FC_EXPECT(strcmp(d->kb.text, "abC") == 0);
    tap_rect(d, kb_key(DlKbLetters, DlKeyMode, 0));
    FC_EXPECT_EQ_INT(d->kb.layout, DlKbSymbols);
    FC_EXPECT(fake_drew("字母"));
    tap_char(d, '!');
    tap_rect(d, kb_key(DlKbSymbols, DlKeyMode, 0));
    tap_char(d, '1');
    tap_rect(d, kb_key(DlKbLetters, DlKeySpace, 0));
    tap_rect(d, kb_key(DlKbLetters, DlKeyBack, 0));
    FC_EXPECT(strcmp(d->kb.text, "abC!1") == 0);
    fake_clear_log();
    tap_rect(d, DL_PASS_SHOW);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshFast);
    FC_EXPECT(same_rect(fake.updates[0].area, desktop_union(DL_PASS_BOX, DL_PASS_SHOW)));
    FC_EXPECT(fake_drew("*****"));
    FC_EXPECT(fake_drew("隐藏"));
    FC_EXPECT(!fake_drew("abC!1"));
    // Connect (no SNTP during Wi-Fi connect).
    fake_clear_log();
    tap_rect(d, kb_key(DlKbLetters, DlKeyConnect, 0));
    FC_EXPECT_EQ_INT(fake.connect_calls, 1);
    FC_EXPECT(strcmp(fake.connect_ssid, "MyWiFi") == 0);
    FC_EXPECT(strcmp(fake.connect_pass, "abC!1") == 0);
    FC_EXPECT(fake_drew("正在连接 MyWiFi…"));
    FC_EXPECT(!fake_drew("*****"));
    fake_clear_log();
    tap_rect(d, kb_key(DlKbLetters, DlKeyChar, 'a'));             // no keyboard while connecting
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    net_event(d, FcNetConnecting, FcNetResultNone);             // still connecting: nothing
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    fake_clear_log();
    connect_network("MyWiFi");
    net_event(d, FcNetIdle, FcNetResultOk);
    FC_EXPECT_EQ_INT(d->view, DlViewNet);
    FC_EXPECT(d->notice_open);
    FC_EXPECT(fake_drew("已连接到 MyWiFi"));
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    FC_EXPECT_EQ_INT(d->kb.len, 0);
    char zero[sizeof d->kb.text];
    memset(zero, 0, sizeof zero);
    FC_EXPECT(memcmp(d->kb.text, zero, sizeof zero) == 0);
}

FC_TEST(password_failure_keeps_input) {
    Desktop* d = pass_page();
    tap_char(d, 'x');
    tap_char(d, 'y');
    tap_rect(d, kb_key(DlKbLetters, DlKeyConnect, 0));
    fake_clear_log();
    net_event(d, FcNetIdle, FcNetResultAuthFailed);
    FC_EXPECT_EQ_INT(d->view, DlViewPass);
    FC_EXPECT_EQ_INT(d->pass_stage, PassInput);
    FC_EXPECT(strcmp(d->kb.text, "xy") == 0);
    FC_EXPECT(fake_drew("密码错误"));
    FC_EXPECT(fake_drew("xy"));
}

FC_TEST(password_cancel_and_limits) {
    Desktop* d = pass_page();
    tap_char(d, 'p');
    fake_clear_log();
    back(d);                                                      // left key: back to the list
    FC_EXPECT_EQ_INT(d->view, DlViewScan);
    FC_EXPECT_EQ_INT(d->kb.len, 0);
    FC_EXPECT_EQ_INT(d->kb.text[0], 0);
    FC_EXPECT_EQ_INT(fake.connect_calls, 0);
    FC_EXPECT(fake_drew("MyWiFi"));                              // list kept, not rescanned
    FC_EXPECT_EQ_INT(fake.scan_starts, 1);
    tap_rect(d, dl_menu_row(0));
    tap_char(d, 'p');
    tap_rect(d, DL_CLOSE_BUTTON);                                 // "取消"
    FC_EXPECT_EQ_INT(d->view, DlViewScan);
    FC_EXPECT_EQ_INT(d->kb.len, 0);
    tap_rect(d, dl_menu_row(0));
    tap(d, 20, 30);                                               // status bar = middle key: home
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    FC_EXPECT_EQ_INT(d->kb.len, 0);
    open_net(d);
    tap_rect(d, dl_big_button(DlViewNet, 0));
    net_event(d, FcNetIdle, FcNetResultNone);
    tap_rect(d, dl_menu_row(0));
    for (int i = 0; i < 70; i++) tap_char(d, 'k');
    FC_EXPECT_EQ_INT(d->kb.len, 64);
}

FC_TEST(key_moved_off_is_restored) {
    Desktop* d = pass_page();
    const DlRect k = kb_key(DlKbLetters, DlKeyChar, 'k');
    fake_clear_log();
    FcEvent ev = { .type = FcEventTouchDown, .x = (int16_t)(k.x + 30), .y = (int16_t)(k.y + 40) };
    on_event(d, &ev);
    FcCanvas* c = fc_gui_desktop_canvas();
    FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, k.x + 6, k.y + 6), 0);   // inverted
    ev.type = FcEventTouchUp;
    ev.y = 400;
    on_event(d, &ev);
    FC_EXPECT_EQ_INT(fc_canvas_get_pixel(c, k.x + 6, k.y + 6), 15);  // restored
    FC_EXPECT_EQ_INT(d->kb.len, 0);
    FC_REQUIRE(fake.update_count == 2);
    FC_EXPECT(same_rect(fake.updates[1].area, k));
    FC_EXPECT_EQ_INT(fake.updates[1].mode, FcRefreshFast);
}

FC_TEST(time_page_steps_and_saves) {
    Desktop* d = begin(3);
    open_time(d);
    FC_EXPECT_EQ_INT(d->view, DlViewTime);
    FC_EXPECT(fake_drew("时间设置"));
    FC_EXPECT(fake_drew("2026-12-15  14:05"));
    FC_EXPECT(fake_drew("2026"));
    FC_EXPECT(fake_drew("05"));
    FC_EXPECT(fake_drew("年"));
    FC_EXPECT(fake_drew("保存"));
    FC_EXPECT(fake_drew("联网同步"));
    fake_clear_log();
    tap_rect(d, dl_time_up(DlTimeDay));
    FC_EXPECT_EQ_INT(d->tedit.day, 16);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshFast);
    FC_EXPECT(same_rect(fake.updates[0].area, dl_time_num(DlTimeDay)));
    FC_EXPECT(fake_drew("16"));
    d->tedit = (DlTimeEdit){ 2024, 1, 31, 8, 0 };
    fake_clear_log();
    tap_rect(d, dl_time_up(DlTimeMonth));
    FC_EXPECT_EQ_INT(d->tedit.day, 29);
    FC_EXPECT(same_rect(fake.updates[0].area, DL_TNUM_ROW));
    tap_rect(d, dl_time_down(DlTimeMinute));
    FC_EXPECT_EQ_INT(d->tedit.minute, 59);
    fake_clear_log();
    tap_rect(d, dl_big_button(DlViewTime, 0));
    FC_EXPECT_EQ_INT(fake.time_sets, 1);
    FC_EXPECT(fake.time_set_value == 1709193600u + 59u * 60u);
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT(d->notice_open);
    FC_EXPECT(fake_drew("时间已设置"));
}

FC_TEST(time_page_minute_and_network_sync) {
    Desktop* d = begin(3);
    open_time(d);
    fake.status.unix_sec += 60;
    fake_clear_log();
    send(d, FcSysEventMinute);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshFast);
    FC_EXPECT(same_rect(fake.updates[0].area, DL_TNOW_AREA));
    FC_EXPECT(fake_drew("2026-12-15  14:06"));
    // Even with a saved network, if NOT connected, "联网同步" cannot be tapped!
    save_network("MyWiFi");
    send(d, FcSysEventNet);
    fake_clear_log();
    tap_rect(d, dl_big_button(DlViewTime, 1));
    FC_EXPECT_EQ_INT(fake.sync_calls, 0);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    // Once connected, button becomes clickable and stays on Time Settings while syncing.
    connect_network("MyWiFi");
    send(d, FcSysEventNet);
    FC_EXPECT_EQ_INT(fake.update_count, 1);
    fake_clear_log();
    tap_rect(d, dl_big_button(DlViewTime, 1));
    FC_EXPECT_EQ_INT(fake.sync_calls, 1);
    FC_EXPECT_EQ_INT(d->view, DlViewTime);
    FC_EXPECT(fake_drew("同步中…"));
    // Complete sync -> updates picker & shows notice.
    fake.status.unix_sec += 120;
    fake.net.ever_synced = true;
    fake.net.last_sync_local = fake.status.unix_sec;
    fake_clear_log();
    net_event(d, FcNetIdle, FcNetResultOk);
    FC_EXPECT(d->notice_open);
    FC_EXPECT_EQ_INT(d->view, DlViewTime);
    FC_EXPECT(fake_drew("同步完成 14:08"));
    tap_rect(d, DL_NOTICE_OK);
    // Sync failure notice.
    tap_rect(d, dl_big_button(DlViewTime, 1));
    fake_clear_log();
    net_event(d, FcNetIdle, FcNetResultNtpTimeout);
    FC_EXPECT(fake_drew("同步失败：对时超时"));
    tap_rect(d, DL_NOTICE_OK);
    // Time page with no valid time starts at 2026-01-01 00:00.
    fake.status.time_valid = false;
    send(d, FcSysEventHome);
    open_time(d);
    FC_EXPECT(fake_drew("时间未设置"));
    FC_EXPECT(d->tedit.year == 2026 && d->tedit.month == 1 && d->tedit.day == 1);
}

FC_TEST(wifi_bar_icon_tracks_connection) {
    Desktop* d = begin(3);
    const int title_w = fc_text_width(DL_BAR_TITLE_SIZE, FcFontBold, "FangCunOS");
    const DlRect wbox = dl_bar_wifi(title_w);
    // Initially disconnected: slash pixel is black.
    FC_EXPECT_EQ_INT(pix(wbox.x + 3, wbox.y + 2), 0);
    // Connect -> status bar, subtitle and network tile update, slash disappears (white).
    fake_clear_log();
    connect_network("MyWiFi");
    send(d, FcSysEventNet);
    // 2026-12-16: tiles, subtitle and bar each refresh on their own area only.
    const DlRect all_three[] = { DL_TILE_ROW_AREA, DL_HOME_SUB_AREA, DL_BAR_AREA };
    FC_EXPECT(page_updates_are(all_three, 3));
    FC_EXPECT(fake_drew("已连接"));
    FC_EXPECT_EQ_INT(pix(wbox.x + 3, wbox.y + 2), 15);
    // RSSI drops from strong to weak while connected -> bar and network tile update.
    fake_clear_log();
    fake.net.rssi = -85;
    send(d, FcSysEventNet);
    const DlRect tiles_then_bar[] = { DL_TILE_ROW_AREA, DL_BAR_AREA };
    FC_EXPECT(page_updates_are(tiles_then_bar, 2));
    // Disconnect -> status bar, subtitle and network tile update again, slash returns (black).
    fake_clear_log();
    fake.net.connected = false;
    fake.net.rssi = 0;
    send(d, FcSysEventNet);
    FC_EXPECT(page_updates_are(all_three, 3));
    FC_EXPECT(fake_drew("未连接"));
    // A background scan / connect (auto-connect, every minute while offline) does
    // not touch the home page at all.
    fake_clear_log();
    fake.net.activity = FcNetScanning;
    send(d, FcSysEventNet);
    fake.net.activity = FcNetConnecting;
    send(d, FcSysEventNet);
    fake.net.activity = FcNetIdle;
    send(d, FcSysEventNet);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    FC_EXPECT_EQ_INT(pix(wbox.x + 3, wbox.y + 2), 0);
}

/* ---- left key = back, middle key = home, right key ignored ---- */

/// One Back from `d`'s current page: exactly one whole-page Page refresh.
static bool back_is_one_page(Desktop* d) {
    fake_clear_log();
    back(d);
    return fake.update_count == 1 && fake.updates[0].mode == FcRefreshPage && !fake.updates[0].has_area;
}

FC_TEST(back_from_top_subpages_goes_home) {
    static const DlTile k_tiles[] = { DlTileSettings, DlTileNet, DlTileTf, DlTileApps };
    for (size_t i = 0; i < sizeof k_tiles / sizeof k_tiles[0]; i++) {
        Desktop* d = begin(8);
        tap_rect(d, dl_tile_rect(k_tiles[i]));
        FC_EXPECT(d->view != DlViewHome);
        FC_EXPECT(back_is_one_page(d));
        FC_EXPECT_EQ_INT(d->view, DlViewHome);
    }
    Desktop* d = begin(3);
    tap_rect(d, dl_tile_rect(DlTileTf));
    tap_rect(d, DL_CLOSE_BUTTON);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

FC_TEST(back_from_later_page_is_home_not_previous_page) {
    Desktop* d = begin(8);
    open_menu(d);
    tap_rect(d, DL_NEXT_BUTTON);
    FC_REQUIRE(d->page == 1);
    back(d);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

FC_TEST(back_on_home_does_nothing) {
    Desktop* d = begin(3);
    fake_clear_log();
    back(d);
    back(d);
    const FcEvent left_long = { .type = FcEventKeyLong, .key = FcKeyLeft };
    on_event(d, &left_long);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

FC_TEST(right_key_is_ignored) {
    Desktop* d = begin(13);
    const FcEvent right_long = { .type = FcEventKeyLong, .key = FcKeyRight };
    fake_clear_log();
    key(d, FcKeyRight);
    on_event(d, &right_long);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    open_menu(d);
    tap_rect(d, DL_NEXT_BUTTON);
    fake_clear_log();
    key(d, FcKeyRight);
    key(d, FcKeyLeft);
    on_event(d, &right_long);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    FC_EXPECT_EQ_INT(d->page, 1);
    FC_EXPECT_EQ_INT(d->view, DlViewMenu);
    send(d, FcSysEventHome);
    FC_REQUIRE(d->view == DlViewHome && !d->app_running);
    open_sys(d);
    FC_REQUIRE(d->view == DlViewSys);
    fake_clear_log();
    key(d, FcKeyRight);
    FC_EXPECT_EQ_INT(d->page, 0);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    FC_EXPECT_EQ_INT(fake.launch_calls, 0);
}

FC_TEST(back_from_settings_children_goes_to_settings) {
    Desktop* d = begin(3);
    open_sys(d);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, -1);                     // 系统信息 is on the top menu
    tap_rect(d, settings_item_row(d, DlSetNet));
    FC_EXPECT_EQ_INT(d->view, DlViewNet);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, DlTopNet);
    tap_rect(d, settings_item_row(d, DlSetLock));
    FC_EXPECT_EQ_INT(d->view, DlViewLock);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, DlTopLock);
    tap_rect(d, settings_item_row(d, DlSetTime));
    FC_EXPECT_EQ_INT(d->view, DlViewTime);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, DlTopTime);
    FC_EXPECT(back_is_one_page(d));                         // group page -> top menu
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, -1);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

FC_TEST(back_from_scan_list_goes_to_network) {
    Desktop* d = scan_list();
    FC_REQUIRE(d->view == DlViewScan);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT_EQ_INT(d->view, DlViewNet);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    d = scan_list();
    tap_rect(d, DL_CLOSE_BUTTON);
    FC_EXPECT_EQ_INT(d->view, DlViewNet);
}

FC_TEST(back_from_password_goes_to_scan_list_and_wipes) {
    Desktop* d = pass_page();
    tap_char(d, 's');
    tap_char(d, 'e');
    FC_REQUIRE(d->kb.len == 2);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT_EQ_INT(d->view, DlViewScan);
    FC_EXPECT_EQ_INT(d->kb.len, 0);
    FC_EXPECT_EQ_INT(d->kb.text[0], 0);
    FC_EXPECT_EQ_INT(d->kb.text[1], 0);
    FC_EXPECT_EQ_INT(fake.scan_starts, 1);
    FC_EXPECT(fake_drew("MyWiFi"));
    FC_EXPECT_EQ_INT(fake.connect_calls, 0);
}

FC_TEST(back_while_connecting_is_ignored) {
    Desktop* d = pass_page();
    tap_char(d, 'x');
    tap_rect(d, kb_key(DlKbLetters, DlKeyConnect, 0));
    FC_REQUIRE(d->pass_stage == PassConnecting);
    fake_clear_log();
    back(d);
    tap_rect(d, DL_CLOSE_BUTTON);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    FC_EXPECT_EQ_INT(d->view, DlViewPass);
    send(d, FcSysEventHome);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    FC_EXPECT_EQ_INT(d->kb.len, 0);
    FC_EXPECT_EQ_INT(d->net_wait, NetWaitConnect);
    connect_network("MyWiFi");
    fake_clear_log();
    net_event(d, FcNetIdle, FcNetResultOk);
    FC_EXPECT(d->notice_open);
    FC_EXPECT(fake_drew("已连接到 MyWiFi"));
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

FC_TEST(back_closes_notice_first) {
    Desktop* d = begin(3);
    open_sys(d);
    snprintf(fake.notice, sizeof fake.notice, "提示内容");
    send(d, FcSysEventNotice);
    FC_REQUIRE(d->notice_open);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT(!d->notice_open);
    FC_EXPECT_EQ_INT(d->view, DlViewSys);
    back(d);
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    snprintf(fake.notice, sizeof fake.notice, "提示内容");
    send(d, FcSysEventNotice);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT(!d->notice_open);
    fake_clear_log();
    back(d);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

FC_TEST(back_cancels_a_confirmation) {
    Desktop* d = begin(3);
    save_network("MyWiFi");
    open_net(d);
    tap_rect(d, dl_net_forget_button(0));
    FC_REQUIRE(d->notice_open && d->notice_cancel);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT(!d->notice_open);
    FC_EXPECT_EQ_INT(fake.forget_calls, 0);
    FC_EXPECT_EQ_INT(d->view, DlViewNet);
}

FC_TEST(middle_key_goes_home_through_notices) {
    Desktop* d = pass_page();
    fake_clear_log();
    send(d, FcSysEventHome);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    FC_EXPECT_EQ_INT(fake.update_count, 1);
    save_network("MyWiFi");
    open_net(d);
    tap_rect(d, dl_net_forget_button(0));
    fake_clear_log();
    send(d, FcSysEventHome);
    FC_EXPECT(!d->notice_open);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    FC_EXPECT_EQ_INT(fake.forget_calls, 0);
    FC_REQUIRE(fake.update_count == 1);
    FC_EXPECT_EQ_INT(fake.updates[0].mode, FcRefreshPage);
    snprintf(fake.notice, sizeof fake.notice, "提示内容");
    send(d, FcSysEventNotice);
    fake_clear_log();
    send(d, FcSysEventHome);
    FC_EXPECT(!d->notice_open);
    FC_EXPECT_EQ_INT(fake.update_count, 1);
    fake_clear_log();
    send(d, FcSysEventHome);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
}

/* ---- M3 settings pages ---- */

static bool one_page_update(void) {
    return fake.update_count >= 1 && fake.updates[fake.update_count - 1].mode == FcRefreshPage &&
           !fake.updates[fake.update_count - 1].has_area;
}

// 2026-12-20 (设置菜单整理): the top menu is one page; 0.6.5: 6 rows (显示 added).
FC_TEST(settings_menu_is_one_page_of_five) {
    Desktop* d = begin(3);
    fake_clear_log();
    open_settings(d);
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, -1);
    const DlHitState st = desktop_hit_state(d);
    FC_EXPECT_EQ_INT(st.rows_on_page, 6);
    FC_EXPECT(!st.has_prev);
    FC_EXPECT(!st.has_next);
    for (int top = 0; top < DL_SETTINGS_TOP; top++) FC_EXPECT(fake_drew(dl_settings_top_title(top)));
    FC_EXPECT(fake_drew("系统正常"));
    FC_EXPECT(fake_drew("未连接"));
    FC_EXPECT(fake_drew("2026-12-15  14:05 · 自动对时：开"));
    FC_EXPECT(fake_drew("5 分钟锁屏 · 5 分钟睡眠"));
    FC_EXPECT(fake_drew("开 · 按键音关"));
    FC_EXPECT(fake_drew("16 级灰度 · 每 14 次换页清残影"));
    FC_EXPECT(fake_drew("FangCunOS 0.2 · Read Pico"));
    FC_EXPECT(!fake_drew("1 / 1"));                         // one page: no footer
    FC_EXPECT(!fake_drew("下一页"));
    // Items of the group pages are not on the top menu; the IMU is not read for it.
    FC_EXPECT(!fake_drew("睡眠方式"));
    FC_EXPECT(!fake_drew("Wi-Fi 自动连接"));
    FC_EXPECT_EQ_INT(fake.sys_reads, 0);
    // The page buttons' place does nothing.
    fake_clear_log();
    tap_rect(d, DL_NEXT_BUTTON);
    key(d, FcKeyRight);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
}

FC_TEST(settings_top_summaries_follow_state) {
    Desktop* d = begin(3);
    fake.healthy = false;
    fake.net.connected = true;
    snprintf(fake.net.ssid, sizeof fake.net.ssid, "%s", "HomeAP");
    fake.link.client_active = true;
    fake.settings[FcSettingTimeAutoSync] = 0;
    fake.lock_timeout_sec = 60u;
    fake.settings[FcSettingSleepAfterSec] = 0u;
    fake_clear_log();
    open_settings(d);
    FC_EXPECT(fake_drew("系统异常"));
    FC_EXPECT(fake_drew("HomeAP · 电脑已连接"));
    FC_EXPECT(fake_drew("2026-12-15  14:05 · 自动对时：关"));
    FC_EXPECT(fake_drew("1 分钟锁屏 · 锁屏后立即睡眠"));
    fake.net.connected = false;
    fake_clear_log();
    send(d, FcSysEventStatus);
    FC_EXPECT(fake_drew("未连接 · 电脑已连接"));
}

FC_TEST(settings_group_pages_list_their_rows) {
    static const struct {
        int top;
        int rows;
        const char* const titles[5];
    } k_groups[] = {
        { DlTopNet, 3, { "Wi-Fi", "Wi-Fi 自动连接", "电脑连接" } },
        { DlTopTime, 2, { "时间设置", "自动对时" } },
        { DlTopLock, 5, { "自动锁屏", "自动睡眠", "睡眠方式", "拿起唤醒", "自动关机" } },
        { DlTopDisplay, 2, { "换页画质", "清除残影" } },
    };
    for (size_t g = 0; g < sizeof k_groups / sizeof k_groups[0]; g++) {
        Desktop* d = begin(3);
        open_settings(d);
        fake_clear_log();
        tap_rect(d, dl_settings_row(k_groups[g].top));
        FC_EXPECT_EQ_INT(d->view, DlViewSettings);
        FC_EXPECT_EQ_INT(d->set_group, k_groups[g].top);
        FC_EXPECT_EQ_INT(d->set_top_row, k_groups[g].top);
        FC_EXPECT(one_page_update());
        FC_EXPECT(fake_drew(dl_settings_top_title(k_groups[g].top)));   // title bar
        FC_EXPECT_EQ_INT(desktop_hit_state(d).rows_on_page, k_groups[g].rows);
        for (int i = 0; i < k_groups[g].rows; i++) {
            FC_EXPECT(fake_drew(k_groups[g].titles[i]));
            const char* title = dl_settings_title(dl_settings_group_item(k_groups[g].top, i));
            FC_EXPECT(strcmp(title, k_groups[g].titles[i]) == 0);
        }
        FC_EXPECT(!fake_drew("FangCunOS 0.2 · Read Pico"));    // top menu only
        FC_EXPECT(!fake_drew("下一页"));
        FC_EXPECT_EQ_INT(fake.sys_reads, k_groups[g].top == DlTopLock ? 1 : 0);   // IMU for 拿起唤醒 only
        // A tap under the last row does nothing.
        if (k_groups[g].rows < DL_SETTINGS_ROWS) {
            fake_clear_log();
            tap_rect(d, dl_settings_row(k_groups[g].rows));
            FC_EXPECT_EQ_INT(fake.update_count, 0);
            FC_EXPECT_EQ_INT(d->view, DlViewSettings);
        }
    }
}

// From every settings page: back -> its group page (same row) -> top menu (same row) -> home.
FC_TEST(settings_children_return_to_group_and_row) {
    for (int item = 0; item < DL_SETTINGS_TITLES; item++) {
        if (item == DlSetBootTune || item == DlSetOffTune) continue;   // on the sound page
        Desktop* d = begin(3);
        open_settings(d);
        int slot = -1;
        const int top = dl_settings_item_top(item, &slot);
        FC_REQUIRE(top >= 0);
        tap_rect(d, settings_item_row(d, item));
        FC_REQUIRE(d->view != DlViewSettings);
        FC_EXPECT(back_is_one_page(d));
        FC_EXPECT_EQ_INT(d->view, DlViewSettings);
        if (dl_settings_top_is_group(top)) {
            FC_EXPECT_EQ_INT(d->set_group, top);
            FC_EXPECT_EQ_INT(d->set_row, slot);
            FC_EXPECT(fake_drew(dl_settings_top_title(top)));
            FC_EXPECT(back_is_one_page(d));
            FC_EXPECT_EQ_INT(d->view, DlViewSettings);
        }
        FC_EXPECT_EQ_INT(d->set_group, -1);
        FC_EXPECT_EQ_INT(d->set_top_row, top);
        FC_EXPECT(fake_drew("FangCunOS 0.2 · Read Pico"));
        FC_EXPECT(back_is_one_page(d));
        FC_EXPECT_EQ_INT(d->view, DlViewHome);
    }
}

FC_TEST(settings_rows_remembered) {
    Desktop* d = begin(3);
    open_settings(d);
    // Top menu row memory: the group page returns to the row it was opened from.
    tap_rect(d, dl_settings_row(DlTopTime));
    back(d);
    FC_EXPECT_EQ_INT(d->set_group, -1);
    FC_EXPECT_EQ_INT(d->set_top_row, DlTopTime);
    tap_rect(d, dl_settings_row(DlTopLock));
    FC_EXPECT_EQ_INT(d->set_top_row, DlTopLock);
    // Group row memory: two children in a row, each returns to its own row.
    tap_rect(d, dl_settings_row(4));                          // 自动关机
    FC_REQUIRE(d->view == DlViewOption);
    back(d);
    FC_EXPECT_EQ_INT(d->set_group, DlTopLock);
    FC_EXPECT_EQ_INT(d->set_row, 4);
    tap_rect(d, dl_settings_row(0));                          // 自动锁屏
    FC_REQUIRE(d->view == DlViewLock);
    back(d);
    FC_EXPECT_EQ_INT(d->set_row, 0);
    back(d);
    FC_EXPECT_EQ_INT(d->set_group, -1);
    FC_EXPECT_EQ_INT(d->set_top_row, DlTopLock);
    // 系统信息 opens straight from the top menu and returns to it.
    tap_rect(d, dl_settings_row(DlTopSys));
    FC_REQUIRE(d->view == DlViewSys);
    back(d);
    FC_EXPECT_EQ_INT(d->set_group, -1);
    FC_EXPECT_EQ_INT(d->set_top_row, DlTopSys);
    // The time page's 保存 returns to the 时间 group page too.
    tap_rect(d, dl_settings_row(DlTopTime));
    tap_rect(d, dl_settings_row(0));
    FC_REQUIRE(d->view == DlViewTime);
    tap_rect(d, dl_big_button(DlViewTime, 0));
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, DlTopTime);
    // The network tile's page goes home, and settings start on the top menu again.
    send(d, FcSysEventHome);
    if (d->notice_open) send(d, FcSysEventHome);
    FC_REQUIRE(d->view == DlViewHome);
    tap_rect(d, dl_tile_rect(DlTileNet));
    FC_REQUIRE(d->view == DlViewNet);
    back(d);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    open_settings(d);
    FC_EXPECT_EQ_INT(d->set_group, -1);
}

FC_TEST(sleep_tier_page_lists_three_with_descriptions) {
    Desktop* d = begin(3);
    open_settings(d);
    settings_open_group(d, DlTopLock);
    fake_clear_log();
    tap_rect(d, settings_item_row(d, DlSetSleep));
    FC_EXPECT_EQ_INT(d->view, DlViewOption);
    FC_EXPECT_EQ_INT(d->opt_item, DlSetSleep);
    FC_EXPECT(fake_drew("睡眠方式"));
    FC_EXPECT(fake_drew("自动睡眠时用哪种方式省电"));
    FC_EXPECT(fake_drew("浅睡"));
    FC_EXPECT(fake_drew("软睡"));
    FC_EXPECT(fake_drew("关机"));
    FC_EXPECT(fake_drew("耗电少，按电源键立即回到原来的界面"));
    FC_EXPECT(fake_drew("更省电，短按电源键重新开机"));
    FC_EXPECT(fake_drew("最省电，长按电源键开机"));
    FC_EXPECT(fake_drew("当前"));
    FC_EXPECT(fake_drew("返回"));
    FC_EXPECT(!fake_drew("下一页"));                         // no scrolling, no paging
    fake_clear_log();
    tap_rect(d, dl_lock_row(1));
    FC_EXPECT_EQ_INT(fake.settings[FcSettingSleepTier], FcSleepTierSoft);
    FC_EXPECT_EQ_INT(fake.setting_sets, 1);
    FC_EXPECT(!d->notice_open);
    FC_EXPECT(one_page_update());
    // The tap past the last option does nothing.
    fake_clear_log();
    tap_rect(d, dl_lock_row(3));
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    FC_EXPECT_EQ_INT(fake.setting_sets, 1);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, DlTopLock);
    FC_EXPECT_EQ_INT(d->set_row, 2);                        // 睡眠方式 row
    FC_EXPECT(fake_drew("软睡"));
}

FC_TEST(auto_off_only_light_but_still_changeable) {
    Desktop* d = begin(3);
    fake.settings[FcSettingSleepTier] = FcSleepTierSoft;
    open_settings(d);
    fake_clear_log();
    settings_open_group(d, DlTopLock);
    FC_EXPECT(fake_drew("仅浅睡时有效"));
    FC_EXPECT(!fake_drew("2 小时"));
    fake_clear_log();
    tap_rect(d, settings_item_row(d, DlSetAutoOff));
    FC_EXPECT_EQ_INT(d->view, DlViewOption);
    FC_EXPECT_EQ_INT(d->opt_item, DlSetAutoOff);
    FC_EXPECT(fake_drew("仅浅睡时有效，当前睡眠方式不是浅睡"));
    FC_EXPECT(fake_drew("从不"));
    FC_EXPECT(fake_drew("30 分钟"));
    FC_EXPECT(fake_drew("1 小时"));
    FC_EXPECT(fake_drew("2 小时"));
    FC_EXPECT(fake_drew("4 小时"));
    tap_rect(d, dl_lock_row(4));
    FC_EXPECT_EQ_INT(fake.settings[FcSettingAutoOffMin], 240u);
    back(d);
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, DlTopLock);              // back to the group it came from
    FC_EXPECT_EQ_INT(d->set_row, 4);
    // Light again: the row shows the value.
    fake.settings[FcSettingSleepTier] = FcSleepTierLight;
    fake_clear_log();
    send(d, FcSysEventSettings);
    FC_EXPECT(one_page_update());
    FC_EXPECT(fake_drew("4 小时"));
    FC_EXPECT(!fake_drew("仅浅睡时有效"));
}

FC_TEST(pickup_unavailable_without_imu) {
    Desktop* d = begin(3);
    fake.sys.imu_ok = false;
    open_settings(d);
    FC_EXPECT(!fake_drew("不可用"));
    FC_EXPECT_EQ_INT(fake.sys_reads, 0);                    // not read on the top menu
    settings_open_group(d, DlTopLock);
    FC_EXPECT(fake_drew("不可用"));
    fake_clear_log();
    tap_rect(d, settings_item_row(d, DlSetPickup));
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(fake.update_count, 0);                 // no feedback, nothing
}

FC_TEST(pickup_wifi_and_ntp_switches) {
    Desktop* d = begin(3);
    open_settings(d);
    static const struct {
        int item;
        FcSettingId id;
        const char* hint;
    } k_items[] = {
        { DlSetPickup, FcSettingPickupWake, "浅睡时拿起设备会唤醒联网，不会解锁" },
        { DlSetWifiAuto, FcSettingWifiAuto, "开机和唤醒后自动连接已保存的网络" },
        { DlSetNtpAuto, FcSettingTimeAutoSync, "连上网络后自动对时，之后每 6 小时一次" },
    };
    for (size_t i = 0; i < sizeof k_items / sizeof k_items[0]; i++) {
        fake_clear_log();
        tap_rect(d, settings_item_row(d, k_items[i].item));
        FC_REQUIRE(d->view == DlViewOption);
        FC_EXPECT_EQ_INT(d->opt_item, k_items[i].item);
        FC_EXPECT(fake_drew(dl_settings_title(k_items[i].item)));
        FC_EXPECT(fake_drew(k_items[i].hint));
        FC_EXPECT(fake_drew("开"));
        FC_EXPECT(fake_drew("关"));
        tap_rect(d, dl_lock_row(1));                         // 关
        FC_EXPECT_EQ_INT(fake.settings[k_items[i].id], 0u);
        tap_rect(d, dl_lock_row(0));                         // 开
        FC_EXPECT_EQ_INT(fake.settings[k_items[i].id], 1u);
        tap_rect(d, dl_lock_row(1));
        FC_EXPECT(back_is_one_page(d));
        FC_EXPECT_EQ_INT(d->view, DlViewSettings);
        int slot = -1;
        FC_EXPECT_EQ_INT(d->set_group, dl_settings_item_top(k_items[i].item, &slot));
        FC_EXPECT_EQ_INT(d->set_row, slot);
    }
    FC_EXPECT(fake_drew("关"));
    FC_EXPECT_EQ_INT(fake.setting_sets, 9);
}

FC_TEST(save_failure_shows_notice) {
    Desktop* d = begin(3);
    open_settings(d);
    tap_rect(d, settings_item_row(d, DlSetSleep));
    fake.setting_err = ESP_FAIL;
    fake_clear_log();
    tap_rect(d, dl_lock_row(2));
    FC_EXPECT(d->notice_open);
    FC_EXPECT(fake_drew("保存失败，重启后可能恢复原值"));
    FC_EXPECT_EQ_INT(fake.settings[FcSettingSleepTier], FcSleepTierOff);   // in effect anyway
    back(d);                                                 // closes the notice only
    FC_EXPECT(!d->notice_open);
    FC_EXPECT_EQ_INT(d->view, DlViewOption);
    // The lock page reports it the same way.
    back(d);
    tap_rect(d, settings_item_row(d, DlSetLock));
    fake_clear_log();
    tap_rect(d, dl_lock_row(0));
    FC_EXPECT(d->notice_open);
    FC_EXPECT(fake_drew("保存失败，重启后可能恢复原值"));
}

FC_TEST(settings_event_redraws_only_on_change) {
    Desktop* d = begin(3);
    // Home: nothing to redraw.
    fake_clear_log();
    fake.settings[FcSettingWifiAuto] = 0;
    send(d, FcSysEventSettings);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    // Own change: drawn once by the tap, the event that follows draws nothing.
    open_settings(d);
    tap_rect(d, settings_item_row(d, DlSetSleep));
    tap_rect(d, dl_lock_row(1));
    fake_clear_log();
    send(d, FcSysEventSettings);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    // Changed elsewhere (e.g. by a future app): redrawn.
    fake.settings[FcSettingSleepTier] = FcSleepTierLight;
    send(d, FcSysEventSettings);
    FC_EXPECT(one_page_update());
    // Settings menu and lock page too.
    back(d);
    fake.settings[FcSettingSleepTier] = FcSleepTierOff;
    fake_clear_log();
    send(d, FcSysEventSettings);
    FC_EXPECT(one_page_update());
    FC_EXPECT(fake_drew("关机"));
    tap_rect(d, settings_item_row(d, DlSetLock));
    fake.lock_timeout_sec = 600;
    fake_clear_log();
    send(d, FcSysEventSettings);
    FC_EXPECT(one_page_update());
    // Not redrawn under an app.
    fake.running = true;
    d->app_running = true;
    fake.lock_timeout_sec = 60;
    fake_clear_log();
    send(d, FcSysEventSettings);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
}

FC_TEST(option_page_keys) {
    Desktop* d = begin(3);
    open_settings(d);
    tap_rect(d, settings_item_row(d, DlSetNtpAuto));
    FC_REQUIRE(d->view == DlViewOption);
    tap_rect(d, DL_CLOSE_BUTTON);                            // "返回" = left key
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, DlTopTime);
    tap_rect(d, settings_item_row(d, DlSetWifiAuto));
    FC_REQUIRE(d->view == DlViewOption);
    fake_clear_log();
    key(d, FcKeyRight);                                     // the app key does nothing here
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    send(d, FcSysEventHome);                                // middle key
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    // Settings from home starts on the top menu again.
    open_settings(d);
    FC_EXPECT_EQ_INT(d->set_group, -1);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

/* ---- M3.5 network page and M3.4 sound page ---- */

FC_TEST(net_auto_switch_is_the_wifi_auto_setting) {
    Desktop* d = begin(3);
    open_net(d);
    FC_EXPECT(fake_drew("自动连接"));
    fake_clear_log();
    tap_rect(d, DL_NET_AUTO_ROW);
    FC_EXPECT_EQ_INT(fake.settings[FcSettingWifiAuto], 0u);
    FC_EXPECT(one_page_update());
    fake_clear_log();
    send(d, FcSysEventSettings);                            // our own change: drawn already
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    fake.settings[FcSettingWifiAuto] = 1;                   // changed in the settings menu
    send(d, FcSysEventSettings);
    // 2026-12-16: only the band from the auto row down to the saved list.
    const int bottom = DL_NET_SAVED_ROW_Y0 + DL_NET_SAVED_ROWS * DL_NET_SAVED_ROW_H;
    const DlRect band[] = { { 0, DL_NET_AUTO_ROW.y, DL_SCREEN_W, bottom - DL_NET_AUTO_ROW.y } };
    FC_EXPECT(page_updates_are(band, 1));
    tap_rect(d, dl_switch_rect(DL_NET_AUTO_ROW));            // the switch itself works too
    FC_EXPECT_EQ_INT(fake.settings[FcSettingWifiAuto], 0u);
    // The settings menu shows the same value.
    back(d);
    FC_EXPECT_EQ_INT(d->set_group, DlTopNet);               // back on the 网络与连接 page
    FC_EXPECT(fake_drew("关"));
    // A failed save says so.
    tap_rect(d, settings_item_row(d, DlSetWifiAuto));
    back(d);
    back(d);
    open_net(d);
    fake.setting_err = ESP_FAIL;
    tap_rect(d, DL_NET_AUTO_ROW);
    FC_EXPECT(d->notice_open);
    FC_EXPECT(fake_drew("保存失败，重启后可能恢复原值"));
}

static bool body_is(const Desktop* d, const char* want) { return strcmp(d->notice_body, want) == 0; }

FC_TEST(saved_networks_listed_and_forgotten_one_by_one) {
    Desktop* d = begin(3);
    save_network("Home");
    save_network("Office");
    save_network("Cafe");                                    // most recent
    fake.net.connected = true;
    open_net(d);
    FC_EXPECT_EQ_INT(d->saved_count, 3);
    FC_EXPECT(fake_drew("Home"));
    FC_EXPECT(fake_drew("Office"));
    FC_EXPECT(fake_drew("已连接"));
    FC_EXPECT(strcmp(d->saved[0], "Cafe") == 0);
    // Forget "Office" (row 1): confirmation names it.
    tap_rect(d, dl_net_forget_button(1));
    FC_REQUIRE(d->notice_open && d->notice_cancel);
    FC_EXPECT(body_is(d, "删除保存的网络 “Office”，之后不再自动连接。"));
    fake_clear_log();
    tap_rect(d, DL_NOTICE_OK2);
    FC_EXPECT(strcmp(fake.forgot_ssid, "Office") == 0);
    FC_EXPECT(one_page_update());
    FC_EXPECT_EQ_INT(d->saved_count, 2);
    FC_EXPECT(!fake_drew("Office"));
    // Row 2 is gone: its button does nothing now.
    fake_clear_log();
    tap_rect(d, dl_net_forget_button(2));
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    // Busy: "忘记" does nothing.
    fake.net.activity = FcNetConnecting;
    tap_rect(d, dl_net_forget_button(0));
    FC_EXPECT(!d->notice_open);
}

FC_TEST(saved_network_in_scan_connects_without_password) {
    Desktop* d = begin(3);
    save_network("MyWiFi");
    fake_add_ap("MyWiFi", -50, true);
    fake_add_ap("Cafe", -80, true);
    open_net(d);
    tap_rect(d, dl_big_button(DlViewNet, 0));
    net_event(d, FcNetIdle, FcNetResultNone);
    FC_REQUIRE(d->view == DlViewScan);
    FC_EXPECT(d->aps[0].saved);
    FC_EXPECT(!d->aps[1].saved);
    fake_clear_log();
    tap_rect(d, dl_menu_row(0));
    FC_EXPECT_EQ_INT(fake.connect_saved_calls, 1);
    FC_EXPECT_EQ_INT(fake.connect_calls, 0);
    FC_EXPECT_EQ_INT(d->view, DlViewPass);
    FC_EXPECT_EQ_INT(d->pass_stage, PassConnecting);
    FC_EXPECT(fake_drew("正在连接 MyWiFi…"));
    fake.net.connected = true;
    net_event(d, FcNetIdle, FcNetResultOk);
    FC_EXPECT_EQ_INT(d->view, DlViewNet);
    FC_EXPECT(fake_drew("已连接到 MyWiFi"));
    // An unsaved secured network still asks for the password.
    back(d);
    tap_rect(d, dl_big_button(DlViewNet, 0));
    net_event(d, FcNetIdle, FcNetResultNone);
    tap_rect(d, dl_menu_row(1));
    FC_EXPECT_EQ_INT(d->view, DlViewPass);
    FC_EXPECT_EQ_INT(d->pass_stage, PassInput);
    FC_EXPECT_EQ_INT(fake.connect_saved_calls, 1);
}

FC_TEST(saved_network_with_changed_password_asks_for_it) {
    Desktop* d = begin(3);
    save_network("MyWiFi");
    fake_add_ap("MyWiFi", -50, true);
    open_net(d);
    tap_rect(d, dl_big_button(DlViewNet, 0));
    net_event(d, FcNetIdle, FcNetResultNone);
    tap_rect(d, dl_menu_row(0));
    FC_REQUIRE(d->pass_stage == PassConnecting);
    net_event(d, FcNetIdle, FcNetResultAuthFailed);
    FC_EXPECT_EQ_INT(d->view, DlViewPass);
    FC_EXPECT_EQ_INT(d->pass_stage, PassInput);
    FC_EXPECT(!d->pass_open);
    FC_EXPECT(!d->pass_saved);
    FC_EXPECT(d->pass_error[0] != '\0');
    FC_EXPECT(!d->notice_open);
    // Other failures go back to the list with a notice.
    back(d);
    tap_rect(d, dl_menu_row(0));
    net_event(d, FcNetIdle, FcNetResultNotFound);
    FC_EXPECT_EQ_INT(d->view, DlViewScan);
    FC_EXPECT(d->notice_open);
}

static void open_sound(Desktop* d) {
    open_settings(d);
    tap_rect(d, settings_item_row(d, DlSetSound));
}

FC_TEST(sound_page_switches_and_tunes) {
    Desktop* d = begin(3);
    fake_clear_log();
    open_settings(d);
    FC_EXPECT(fake_drew("声音"));
    FC_EXPECT(fake_drew("开 · 按键音关"));
    fake_clear_log();
    tap_rect(d, settings_item_row(d, DlSetSound));
    FC_REQUIRE(d->view == DlViewSound);
    FC_EXPECT(fake_drew("总开关"));
    FC_EXPECT(fake_drew("按键音"));
    FC_EXPECT(fake_drew("开机音乐"));
    FC_EXPECT(fake_drew("关机音乐"));
    FC_EXPECT(fake_drew("原创"));
    // Switches.
    fake_clear_log();
    tap_rect(d, dl_settings_row(DlSoundMain));
    FC_EXPECT_EQ_INT(fake.settings[FcSettingSound], 0u);
    FC_EXPECT(one_page_update());
    FC_EXPECT(fake_drew("所有声音都不播放，包括应用的声音"));
    tap_rect(d, dl_settings_row(DlSoundKey));
    FC_EXPECT_EQ_INT(fake.settings[FcSettingKeyClick], 1u);
    tap_rect(d, dl_settings_row(DlSoundMain));
    FC_EXPECT_EQ_INT(fake.settings[FcSettingSound], 1u);
    FC_EXPECT_EQ_INT(fake.previews, 0);
    // Boot tune: the radio page previews each tap.
    fake_clear_log();
    tap_rect(d, dl_settings_row(DlSoundBoot));
    FC_REQUIRE(d->view == DlViewOption);
    FC_EXPECT_EQ_INT(d->opt_item, DlSetBootTune);
    FC_EXPECT(fake_drew("开机音乐"));
    FC_EXPECT(fake_drew("点一下选项即可试听"));
    FC_EXPECT(fake_drew("欢乐颂"));
    FC_EXPECT(fake_drew("致爱丽丝"));
    FC_EXPECT(fake_drew("大华尔兹"));
    FC_EXPECT(fake_drew("无"));
    tap_rect(d, dl_lock_row(1));                             // 欢乐颂
    FC_EXPECT_EQ_INT(fake.settings[FcSettingBootTune], FcTuneOdeToJoy);
    FC_EXPECT_EQ_INT(fake.previews, 1);
    FC_EXPECT_EQ_INT(fake.preview_tune, FcTuneOdeToJoy);
    FC_EXPECT(!fake.preview_shutdown);
    FC_EXPECT(back_is_one_page(d));
    FC_EXPECT_EQ_INT(d->view, DlViewSound);
    FC_EXPECT(fake_drew("欢乐颂"));
    // Shutdown tune: "无".
    tap_rect(d, dl_settings_row(DlSoundOff));
    FC_REQUIRE(d->opt_item == DlSetOffTune);
    tap_rect(d, dl_lock_row(4));
    FC_EXPECT_EQ_INT(fake.settings[FcSettingShutdownTune], FcTuneNone);
    FC_EXPECT_EQ_INT(fake.previews, 2);
    FC_EXPECT(fake.preview_shutdown);
    // Back: tune page -> sound -> settings top menu -> home.
    back(d);
    FC_EXPECT_EQ_INT(d->view, DlViewSound);
    back(d);
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, -1);
    FC_EXPECT_EQ_INT(d->set_top_row, DlTopSound);
    back(d);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

FC_TEST(sound_page_settings_event_and_home_key) {
    Desktop* d = begin(3);
    open_sound(d);
    fake_clear_log();
    send(d, FcSysEventSettings);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    fake.settings[FcSettingKeyClick] = 1;
    send(d, FcSysEventSettings);
    FC_EXPECT(one_page_update());
    send(d, FcSysEventHome);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

/* ---- M4 FCLink ---- */

static void open_link(Desktop* d) {
    open_settings(d);
    tap_rect(d, settings_item_row(d, DlSetLink));
}

FC_TEST(link_page_switch_and_address) {
    Desktop* d = begin(3);
    fake_clear_log();
    open_link(d);
    FC_EXPECT_EQ_INT(d->view, DlViewLink);
    FC_EXPECT(fake_drew("电脑连接"));
    FC_EXPECT(fake_drew("未开启"));
    FC_EXPECT(fake_drew("没有"));
    tap_rect(d, dl_big_button(DlViewLink, 0));                  // nothing paired: disabled
    FC_EXPECT(!d->notice_open);
    fake_clear_log();
    tap_rect(d, dl_settings_row(DlLinkSwitch));
    FC_EXPECT_EQ_INT(fake.settings[FcSettingLink], 1);
    FC_EXPECT(fake_drew("未连接 Wi-Fi"));
    tap_rect(d, dl_settings_row(DlLinkAddress));                 // shows only
    FC_EXPECT_EQ_INT(fake.settings[FcSettingLink], 1);
    // The server comes up: a Net event redraws the page with the address.
    fake.net.connected = true;
    fake.link.running = true;
    snprintf(fake.link.ip, sizeof fake.link.ip, "192.168.1.23");
    fake_clear_log();
    send(d, FcSysEventNet);
    FC_EXPECT(one_page_update());
    FC_EXPECT(fake_drew("192.168.1.23:7880"));
    fake_clear_log();
    send(d, FcSysEventNet);
    FC_EXPECT_EQ_INT(fake.update_count, 0);                     // nothing changed
    back(d);
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, DlTopNet);
    FC_EXPECT_EQ_INT(d->set_row, 2);                        // 电脑连接 row
}

FC_TEST(link_unpair_all_asks_first) {
    Desktop* d = begin(3);
    fake.settings[FcSettingLink] = 1;
    fake.link.paired_hosts = 2;
    open_link(d);
    FC_EXPECT(fake_drew("2 台"));
    tap_rect(d, dl_big_button(DlViewLink, 0));
    FC_EXPECT(d->notice_open && d->notice_cancel);
    tap_rect(d, DL_NOTICE_CANCEL);
    FC_EXPECT_EQ_INT(fake.unpair_calls, 0);
    tap_rect(d, dl_big_button(DlViewLink, 0));
    fake_clear_log();
    tap_rect(d, DL_NOTICE_OK2);
    FC_EXPECT_EQ_INT(fake.unpair_calls, 1);
    FC_EXPECT(!d->notice_open);
    FC_EXPECT(fake_drew("没有"));
    fake.link.paired_hosts = 1;
    fake.unpair_err = ESP_FAIL;
    desktop_redraw_page(d);
    tap_rect(d, dl_big_button(DlViewLink, 0));
    tap_rect(d, DL_NOTICE_OK2);
    FC_EXPECT(d->notice_open && !d->notice_cancel);             // failure notice
}

FC_TEST(link_pair_prompt_shows_code_and_cancels) {
    Desktop* d = begin(3);
    fake_prompt_pair(7, "DESKTOP-1", "123456");
    fake_clear_log();
    send(d, FcSysEventLink);
    FC_EXPECT(d->link_open);
    FC_EXPECT(one_page_update());
    FC_EXPECT(fake_drew("配对请求"));
    FC_EXPECT(fake_drew("123456"));
    fake_clear_log();
    send(d, FcSysEventLink);                                    // same prompt: nothing
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    tap_rect(d, dl_tile_rect(DlTileApps));                       // under the box: ignored
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    send(d, FcSysEventMinute);                                  // no clock refresh over the box
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    tap_rect(d, DL_LINK_CANCEL);
    FC_EXPECT_EQ_INT(fake.replies, 1);
    FC_EXPECT_EQ_INT(fake.reply_id, 7);
    FC_EXPECT_EQ_INT(fake.reply_answer, FcLinkAnswerCancel);
    FC_EXPECT(!d->link_open);
}

FC_TEST(link_prompt_closed_by_the_system) {
    Desktop* d = begin(3);
    open_settings(d);
    fake_prompt_pair(8, "PC", "000111");
    send(d, FcSysEventLink);
    FC_EXPECT(d->link_open);
    fake_prompt_close();                                         // paired, expired ...
    fake_clear_log();
    send(d, FcSysEventLink);
    FC_EXPECT(!d->link_open);
    FC_EXPECT(one_page_update());
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(fake.replies, 0);
}

FC_TEST(link_ota_prompt_accept_and_keys) {
    Desktop* d = begin(3);
    fake_prompt_ota(9, "0.4.0");
    send(d, FcSysEventLink);
    FC_EXPECT(fake_drew("系统升级"));
    FC_EXPECT(fake_drew("0.4.0"));
    tap_rect(d, DL_LINK_YES);
    FC_EXPECT_EQ_INT(fake.reply_answer, FcLinkAnswerAccept);
    FC_EXPECT(!d->link_open);
    // Left key cancels.
    fake_prompt_ota(10, "0.4.1");
    send(d, FcSysEventLink);
    back(d);
    FC_EXPECT_EQ_INT(fake.reply_id, 10);
    FC_EXPECT_EQ_INT(fake.reply_answer, FcLinkAnswerCancel);
    // Middle key cancels and goes home from a sub-page.
    open_settings(d);
    fake_prompt_ota(11, "0.4.2");
    send(d, FcSysEventLink);
    send(d, FcSysEventHome);
    FC_EXPECT_EQ_INT(fake.reply_id, 11);
    FC_EXPECT_EQ_INT(fake.reply_answer, FcLinkAnswerCancel);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
    FC_EXPECT(!d->link_open);
}

FC_TEST(link_prompt_holds_notices_and_skips_apps) {
    Desktop* d = begin(3);
    fake_prompt_pair(12, "PC", "222333");
    send(d, FcSysEventLink);
    snprintf(fake.notice, sizeof fake.notice, "提示内容");
    send(d, FcSysEventNotice);
    FC_EXPECT(!d->notice_open && d->notice_pending);            // waits for the prompt
    tap_rect(d, DL_LINK_CANCEL);
    FC_EXPECT(d->notice_open);
    // While an app runs the desktop does not show prompts.
    d->notice_open = false;
    d->app_running = true;
    fake_prompt_pair(13, "PC", "444555");
    fake_clear_log();
    send(d, FcSysEventLink);
    FC_EXPECT(!d->link_open);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
}

/* ---- M4 (2026-12-20): 自动睡眠 and the PC connection mark ---- */

FC_TEST(sleep_after_page_under_lock) {
    Desktop* d = begin(3);
    open_settings(d);
    fake_clear_log();
    tap_rect(d, settings_item_row(d, DlSetSleepAfter));
    FC_REQUIRE(d->view == DlViewOption);
    FC_EXPECT_EQ_INT(d->opt_item, DlSetSleepAfter);
    FC_EXPECT(fake_drew("自动睡眠"));
    FC_EXPECT(fake_drew("锁屏后保持联网，到时才睡眠并断开网络"));
    FC_EXPECT(fake_drew("锁屏后立即"));
    FC_EXPECT(fake_drew("1 分钟"));
    FC_EXPECT(fake_drew("5 分钟"));
    FC_EXPECT(fake_drew("10 分钟"));
    FC_EXPECT(fake_drew("30 分钟"));
    tap_rect(d, dl_lock_row(0));
    FC_EXPECT_EQ_INT(fake.settings[FcSettingSleepAfterSec], 0u);
    tap_rect(d, dl_lock_row(4));
    FC_EXPECT_EQ_INT(fake.settings[FcSettingSleepAfterSec], 1800u);
    fake_clear_log();
    back(d);
    FC_EXPECT_EQ_INT(d->view, DlViewSettings);
    FC_EXPECT_EQ_INT(d->set_group, DlTopLock);
    FC_EXPECT_EQ_INT(d->set_row, 1);                        // 自动睡眠 row
    FC_EXPECT(fake_drew("30 分钟"));
    // The lock page says that a lock keeps the network.
    fake_clear_log();
    tap_rect(d, settings_item_row(d, DlSetLock));
    FC_EXPECT(fake_drew("无操作超过设定时间后自动锁屏，锁屏时保持联网"));
}

static bool pc_icon_drawn(void) {
    const int title_w = fc_text_width(DL_BAR_TITLE_SIZE, FcFontBold, "FangCunOS");
    const DlRect r = dl_bar_pc(title_w);
    return pix(r.x + 1, r.y + 8) == 0 && pix(r.x + r.w / 2, r.y + r.h - 2) == 0;
}

FC_TEST(pc_mode_icon_in_status_bar) {
    Desktop* d = begin(3);
    const int title_w = fc_text_width(DL_BAR_TITLE_SIZE, FcFontBold, "FangCunOS");
    const DlRect wifi = dl_bar_wifi(title_w);
    const DlRect pc = dl_bar_pc(title_w);
    FC_EXPECT(pc.x >= wifi.x + wifi.w);                     // right of the Wi-Fi icon
    FC_EXPECT(pc.y >= 0 && pc.y + pc.h <= DL_BAR_H);
    FC_EXPECT(!pc_icon_drawn());
    // PC mode on: only the status bar, Page, on its own area.
    fake_clear_log();
    fake.link.client_active = true;
    send(d, FcSysEventStatus);
    const DlRect bar[] = { DL_BAR_AREA };
    FC_EXPECT(page_updates_are(bar, 1));
    FC_EXPECT(pc_icon_drawn());
    // No change: nothing.
    fake_clear_log();
    send(d, FcSysEventStatus);
    FC_EXPECT_EQ_INT(fake.update_count, 0);
    // On a sub-page too, and off again (the 时间 group page: nothing on it shows PC mode).
    open_settings(d);
    FC_EXPECT(pc_icon_drawn());
    FC_EXPECT(fake_drew("未连接 · 电脑已连接"));            // the 网络与连接 summary says so too
    settings_open_group(d, DlTopTime);
    fake_clear_log();
    fake.link.client_active = false;
    send(d, FcSysEventStatus);
    FC_EXPECT(page_updates_are(bar, 1));
    FC_EXPECT(!pc_icon_drawn());
    // On the top menu the summary changes: the whole page.
    back(d);
    fake_clear_log();
    fake.link.client_active = true;
    send(d, FcSysEventStatus);
    FC_EXPECT(one_page_update());
    FC_EXPECT(fake_drew("未连接 · 电脑已连接"));
}

/* ---- M5: crash guard and apps started by the system ---- */

FC_TEST(disabled_app_marked_and_enabled_after_confirm) {
    Desktop* d = begin(3);
    fake.apps[1].disabled = true;
    fake.apps[1].crashes = 2;
    fake_clear_log();
    open_menu(d);
    FC_EXPECT(fake_drew("已停用"));
    FC_EXPECT(fake_drew("已停用，点按可重新启用"));
    // A tap asks first; nothing is started.
    char body[192];
    snprintf(body, sizeof body, "%s 连续出错 2 次，已停用。重新启用？", fake.apps[1].name);
    fake_clear_log();
    tap_rect(d, dl_menu_row(1));
    FC_EXPECT(d->notice_open);
    FC_EXPECT(d->notice_cancel);
    FC_EXPECT(fake_drew(body));
    FC_EXPECT_EQ_INT(fake.launch_calls, 0);
    // "取消": still disabled.
    tap_rect(d, DL_NOTICE_CANCEL);
    FC_EXPECT(!d->notice_open);
    FC_EXPECT_EQ_INT(fake.enable_calls, 0);
    FC_EXPECT(fake.apps[1].disabled);
    // "确定": enabled again, not started, the menu redrawn without the mark.
    tap_rect(d, dl_menu_row(1));
    fake_clear_log();
    tap_rect(d, DL_NOTICE_OK2);
    FC_EXPECT(!d->notice_open);
    FC_EXPECT_EQ_INT(fake.enable_calls, 1);
    FC_EXPECT_EQ_INT(fake.enabled_index, 1);
    FC_EXPECT(!fake.apps[1].disabled);
    FC_EXPECT_EQ_INT(fake.launch_calls, 0);
    FC_EXPECT(!d->app_running);
    FC_EXPECT_EQ_INT(d->view, DlViewMenu);
    FC_EXPECT(!fake_drew("已停用"));
    // Now a tap starts it.
    tap_rect(d, dl_menu_row(1));
    FC_EXPECT_EQ_INT(fake.launch_calls, 1);
    FC_EXPECT(d->app_running);
}

FC_TEST(unrunnable_reason_wins_over_disabled) {
    Desktop* d = begin(3);
    fake_set_apps(3, 2);
    fake.apps[2].disabled = true;
    open_menu(d);
    fake_clear_log();
    tap_rect(d, dl_menu_row(2));
    FC_EXPECT(d->notice_open);
    FC_EXPECT(!d->notice_cancel);                        // the plain reason notice
    FC_EXPECT(fake_drew("不是本机型"));
}

FC_TEST(app_started_by_system_is_noticed) {
    Desktop* d = begin(3);
    FC_REQUIRE(!d->app_running);
    fake.running = true;                                   // FCLink / resume started one
    fake_clear_log();
    send(d, FcSysEventStatus);
    FC_EXPECT(d->app_running);
    FC_EXPECT_EQ_INT(fake.update_count, 0);              // the desktop does not draw over it
    tap_rect(d, dl_tile_rect(DlTileApps));
    FC_EXPECT_EQ_INT(d->view, DlViewHome);               // touches are the app's
    fake.running = false;
    send(d, FcSysEventAppExited);
    FC_EXPECT(!d->app_running);
    FC_EXPECT_EQ_INT(d->view, DlViewHome);
}

FC_TEST(lock_page_title_is_auto_lock) {
    Desktop* d = begin(3);
    open_settings(d);
    tap_rect(d, settings_item_row(d, DlSetLock));
    FC_REQUIRE(d->view == DlViewLock);
    FC_EXPECT(fake_drew("自动锁屏"));
    FC_EXPECT(!fake_drew("锁屏设置"));
}

static const FcTestCase k_flow[] = {
    FC_CASE(disabled_app_marked_and_enabled_after_confirm),
    FC_CASE(unrunnable_reason_wins_over_disabled),
    FC_CASE(app_started_by_system_is_noticed),
    FC_CASE(lock_page_title_is_auto_lock),
    FC_CASE(link_page_switch_and_address),
    FC_CASE(link_unpair_all_asks_first),
    FC_CASE(link_pair_prompt_shows_code_and_cancels),
    FC_CASE(link_prompt_closed_by_the_system),
    FC_CASE(link_ota_prompt_accept_and_keys),
    FC_CASE(link_prompt_holds_notices_and_skips_apps),
    FC_CASE(sleep_after_page_under_lock),
    FC_CASE(pc_mode_icon_in_status_bar),
    FC_CASE(boot_one_full_then_fast_bar),
    FC_CASE(home_first_entry_is_full),
    FC_CASE(home_no_card_and_no_time),
    FC_CASE(minute_refreshes_clock_only_when_changed),
    FC_CASE(minute_validity_change_is_page),
    FC_CASE(resume_only_redraws_when_time_moved),
    FC_CASE(status_change_is_page_and_noop_is_skipped),
    FC_CASE(status_tiles_follow_card_and_charge),
    FC_CASE(apps_changed_on_home_counts_runnable_only),
    FC_CASE(status_under_notice_redraws_both),
    FC_CASE(status_on_menu_only_when_card_changes),
    FC_CASE(home_key_on_home_does_nothing),
    FC_CASE(menu_open_inverts_tile_then_page),
    FC_CASE(touch_moved_off_button_does_nothing),
    FC_CASE(menu_paging_keys_and_buttons),
    FC_CASE(menu_close_by_button_bar_and_home_key),
    FC_CASE(menu_empty_states),
    FC_CASE(apps_changed_while_menu_open_clamps_page),
    FC_CASE(launch_inverts_row_fast_then_waits_for_exit),
    FC_CASE(launch_on_second_page_uses_list_index),
    FC_CASE(launch_failure_shows_notice),
    FC_CASE(unrunnable_app_shows_reason),
    FC_CASE(boot_notice_is_part_of_first_full),
    FC_CASE(notice_event_on_home_is_page),
    FC_CASE(notice_while_app_runs_waits_for_exit),
    FC_CASE(second_notice_waits_for_first),
    FC_CASE(started_while_app_running_draws_nothing),
    FC_CASE(default_icon_when_no_icon),
    FC_CASE(default_icon_when_load_fails),
    FC_CASE(bitmap_icon_when_load_works),
    FC_CASE(settings_menu_and_lock_options),
    FC_CASE(settings_menu_is_one_page_of_five), FC_CASE(settings_top_summaries_follow_state),
    FC_CASE(settings_group_pages_list_their_rows), FC_CASE(settings_children_return_to_group_and_row),
    FC_CASE(settings_rows_remembered),
    FC_CASE(sleep_tier_page_lists_three_with_descriptions),
    FC_CASE(auto_off_only_light_but_still_changeable),
    FC_CASE(pickup_unavailable_without_imu),
    FC_CASE(pickup_wifi_and_ntp_switches),
    FC_CASE(save_failure_shows_notice),
    FC_CASE(settings_event_redraws_only_on_change),
    FC_CASE(option_page_keys),
    FC_CASE(net_auto_switch_is_the_wifi_auto_setting),
    FC_CASE(saved_networks_listed_and_forgotten_one_by_one),
    FC_CASE(saved_network_in_scan_connects_without_password),
    FC_CASE(saved_network_with_changed_password_asks_for_it),
    FC_CASE(sound_page_switches_and_tunes),
    FC_CASE(sound_page_settings_event_and_home_key),
    FC_CASE(system_tile_opens_three_tabs),
    FC_CASE(card_page_and_speed_test),
    FC_CASE(card_page_without_card),
    FC_CASE(net_page_buttons_follow_state),
    FC_CASE(forget_asks_first),
    FC_CASE(scan_list_shows_networks),
    FC_CASE(scan_empty_and_failed),
    FC_CASE(open_network_connects_directly),
    FC_CASE(password_keyboard_flow),
    FC_CASE(password_failure_keeps_input),
    FC_CASE(password_cancel_and_limits),
    FC_CASE(key_moved_off_is_restored),
    FC_CASE(time_page_steps_and_saves),
    FC_CASE(time_page_minute_and_network_sync),
    FC_CASE(wifi_bar_icon_tracks_connection),
    FC_CASE(back_from_top_subpages_goes_home),
    FC_CASE(back_from_later_page_is_home_not_previous_page),
    FC_CASE(back_on_home_does_nothing),
    FC_CASE(right_key_is_ignored),
    FC_CASE(back_from_settings_children_goes_to_settings),
    FC_CASE(back_from_scan_list_goes_to_network),
    FC_CASE(back_from_password_goes_to_scan_list_and_wipes),
    FC_CASE(back_while_connecting_is_ignored),
    FC_CASE(back_closes_notice_first),
    FC_CASE(back_cancels_a_confirmation),
    FC_CASE(middle_key_goes_home_through_notices),
};

const FcTestSuite desktop_suite_flow = FC_SUITE("flow", k_flow);
