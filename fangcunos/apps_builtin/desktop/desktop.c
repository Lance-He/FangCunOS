/*
 * The desktop: event loop, view switching, notices, refresh decisions.
 *
 * E-ink rules: only the boot's first home page is Full; every page change, page
 * turn and "刷新" is Page; Fast is used only for black-and-white feedback (pressed
 * buttons and keys, the input box, number boxes) and the minute clock. A Status /
 * AppsChanged / Net event redraws only what changed, with Page.
 */
#include <stdio.h>
#include <string.h>

#include "desktop.h"
#include "desktop_internal.h"
#include "fc_log.h"

static Desktop s_desk;

static bool take_notice(Desktop* d);

/* ---- Views ---- */

void desktop_switch(Desktop* d, DlView view) {
    if (d->view == DlViewPass && view != DlViewPass) desktop_pass_wipe(d);
    d->view = view;
    d->page = 0;
    d->kb_down = -1;
    dl_press_reset(&d->press);
}

void desktop_redraw_page(Desktop* d) {
    const uint32_t t0 = fc_app_millis();
    desktop_draw_all(d);
    const uint32_t t1 = fc_app_millis();
    desktop_present(FcRefreshPage, NULL);
    d->fb_down = false;   // the page replaced any press feedback
    // 0.6.4: tap latency (gui logs the present itself).
    if (d->tap_ms != 0) {
        FC_LOGI(DESKTOP_TAG, "page view=%d: draw %lu ms, total since touch up %lu ms", (int)d->view,
                (unsigned long)(t1 - t0), (unsigned long)(fc_app_millis() - d->tap_ms));
    }
}

void desktop_show(Desktop* d, DlView view) {
    desktop_switch(d, view);
    desktop_redraw_page(d);
}

void desktop_go(Desktop* d, DlView view) {
    switch (view) {
    case DlViewSys: desktop_sys_load(d); break;
    case DlViewCard: desktop_card_load(d); break;
    case DlViewTime: desktop_time_enter(d); break;
    case DlViewScan: desktop_scan_start(d); break;
    default: break;
    }
    desktop_show(d, view);
}

void desktop_go_home(Desktop* d) {
    desktop_show(d, DlViewHome);
}

/* ---- Notices ---- */

void desktop_notice_show(Desktop* d, const char* title, const char* body) {
    snprintf(d->notice_title, sizeof d->notice_title, "%s", title);
    snprintf(d->notice_body, sizeof d->notice_body, "%s", body);
    d->notice_open = true;
    d->notice_cancel = false;
    d->notice_action = NoticeActNone;
    dl_press_reset(&d->press);
    desktop_redraw_page(d);
}

void desktop_confirm_show(Desktop* d, const char* title, const char* body, NoticeAction action) {
    snprintf(d->notice_title, sizeof d->notice_title, "%s", title);
    snprintf(d->notice_body, sizeof d->notice_body, "%s", body);
    d->notice_open = true;
    d->notice_cancel = true;
    d->notice_action = action;
    dl_press_reset(&d->press);
    desktop_redraw_page(d);
}

static void notice_close(Desktop* d, bool ok) {
    const NoticeAction action = ok ? d->notice_action : NoticeActNone;
    d->notice_open = false;
    d->notice_cancel = false;
    d->notice_action = NoticeActNone;
    if (d->notice_pending) {
        d->notice_pending = false;
        take_notice(d);
    }
    dl_press_reset(&d->press);
    if (action == NoticeActForget) {
        desktop_net_forget(d);   // redraws
        return;
    }
    if (action == NoticeActUnpair) {
        desktop_link_unpair(d);  // redraws
        return;
    }
    if (action == NoticeActEnable) {
        desktop_menu_enable(d);  // redraws
        return;
    }
    desktop_redraw_page(d);
}

static bool take_notice(Desktop* d) {
    char text[sizeof d->notice_body];
    if (!fc_sys_take_notice(text, sizeof text)) return false;
    snprintf(d->notice_title, sizeof d->notice_title, "%s", "提示");
    snprintf(d->notice_body, sizeof d->notice_body, "%s", text);
    d->notice_open = true;
    d->notice_cancel = false;
    d->notice_action = NoticeActNone;
    return true;
}

static void enter_home(Desktop* d, FcRefresh mode) {
    desktop_switch(d, DlViewHome);
    d->notice_open = false;
    d->notice_pending = false;
    take_notice(d);
    desktop_link_sync(d);  // M4: a FCLink prompt waiting (never while an app ran)
    desktop_draw_all(d);
    desktop_present(mode, NULL);
}

/* ---- Hit state ---- */

static int view_pages(const Desktop* d) {
    switch (d->view) {
    case DlViewMenu: return dl_page_count(fc_apps_count());
    case DlViewScan: return d->scan == ScanDone ? dl_page_count(d->ap_count) : 1;
    default: return 1;
    }
}

DlHitState desktop_hit_state(const Desktop* d) {
    const int pages = view_pages(d);
    DlHitState st = {
        .view = d->view,
        .link_prompt = d->link_open ? (int)d->link.kind : DlLinkPromptNone,
        .notice_open = d->notice_open,
        .notice_cancel = d->notice_cancel,
        .has_prev = pages > 1 && d->page > 0,
        .has_next = pages > 1 && d->page < pages - 1,
    };
    switch (d->view) {
    case DlViewMenu: st.rows_on_page = dl_page_rows(d->page, fc_apps_count()); break;
    case DlViewSettings: st.rows_on_page = desktop_settings_rows(d); break;
    case DlViewLock: st.rows_on_page = DL_LOCK_OPTIONS; break;
    case DlViewOption: st.rows_on_page = desktop_option_rows(d); break;
    case DlViewSys: st.button2 = true; break;
    case DlViewCard:
        st.button2 = true;
        st.big_mask = desktop_card_buttons(d);
        break;
    case DlViewNet:
        st.big_mask = desktop_net_buttons();
        st.rows_on_page = d->saved_count;
        break;
    case DlViewSound: st.rows_on_page = DL_SOUND_ROWS; break;
    case DlViewLink:
        st.rows_on_page = 1;   // only the switch row reacts
        st.big_mask = desktop_link_buttons();
        break;
    case DlViewScan:
        st.button2 = d->scan != ScanRunning;
        st.rows_on_page = desktop_scan_rows(d);
        break;
    case DlViewPass:
        st.keyboard = d->pass_stage == PassInput;
        st.kb_layout = (int)d->kb.layout;
        break;
    case DlViewTime: st.big_mask = desktop_time_buttons(); break;
    default: break;
    }
    return st;
}

/* ---- Actions ---- */

static void turn_page(Desktop* d, int delta) {
    const int pages = view_pages(d);
    int page = d->page + delta;
    if (page < 0) page = 0;
    if (page > pages - 1) page = pages - 1;
    if (page == d->page) return;
    d->page = page;
    desktop_redraw_page(d);
}

/// One step up the page hierarchy: left key and "返回" / "取消".
///   settings top menu, card, menu      -> home
///   settings group page                -> settings top menu (same row)
///   sys, net, lock, time, options,
///   sound, link                        -> the settings group page (or top menu)
///                                         they were opened from, same row
///   tune options                       -> sound
///   scan list                          -> network
///   password                           -> scan list, password wiped
///   "正在连接…"                         -> nothing (the result is awaited)
void desktop_back(Desktop* d) {
    switch (d->view) {
    case DlViewHome: return;
    case DlViewSettings:
        if (d->set_group >= 0) {
            d->set_group = -1;
            desktop_show(d, DlViewSettings);
            return;
        }
        desktop_go_home(d);
        return;
    case DlViewNet:
        if (d->net_parent != DlViewSettings) {
            desktop_go_home(d);
            return;
        }
        desktop_settings_return(d);
        desktop_redraw_page(d);
        return;
    case DlViewOption:
        if (d->opt_item == DlSetBootTune || d->opt_item == DlSetOffTune) {
            desktop_show(d, DlViewSound);
            return;
        }
        desktop_settings_return(d);
        desktop_redraw_page(d);
        return;
    case DlViewSys:
    case DlViewLock:
    case DlViewTime:
    case DlViewSound:
    case DlViewLink:
        desktop_settings_return(d);
        desktop_redraw_page(d);
        return;
    case DlViewScan: desktop_show(d, DlViewNet); return;
    case DlViewPass:
        if (d->pass_stage == PassInput) desktop_pass_cancel(d);
        return;
    default: desktop_go_home(d); return;
    }
}

static void tap_tile(Desktop* d, int i) {
    switch (i) {
    case DlTileSettings:
        d->set_group = -1;
        d->set_top_row = 0;
        d->set_row = 0;
        desktop_go(d, DlViewSettings);
        break;
    case DlTileNet:
        d->net_parent = DlViewHome;
        desktop_go(d, DlViewNet);
        break;
    case DlTileTf: desktop_go(d, DlViewCard); break;
    case DlTileApps: desktop_go(d, DlViewMenu); break;
    default: break;
    }
}

static void tap_button2(Desktop* d) {
    switch (d->view) {
    case DlViewSys:
        desktop_sys_load(d);
        desktop_redraw_page(d);
        break;
    case DlViewCard:
        desktop_card_load(d);
        desktop_redraw_page(d);
        break;
    case DlViewScan:
        desktop_scan_start(d);
        desktop_redraw_page(d);
        break;
    default: break;
    }
}

static void tap_big(Desktop* d, int i) {
    switch (d->view) {
    case DlViewCard: desktop_card_speed(d); break;
    case DlViewNet: desktop_net_tap_button(d, i); break;
    case DlViewTime: desktop_time_tap_button(d, i); break;
    case DlViewLink: desktop_link_tap_button(d, i); break;
    default: break;
    }
}

static DlRect feedback_rect(const Desktop* d, DlHit hit) {
    switch (hit.kind) {
    case DlHitTile: return dl_tile_rect(hit.index);
    case DlHitBig: return dl_big_button(d->view, hit.index);
    case DlHitButton2: return DL_BUTTON2;
    default: return (DlRect){ 0, 0, 0, 0 };
    }
}

static bool wants_feedback(const Desktop* d, DlHit hit) {
    return dl_hit_has_feedback(hit) && !(hit.kind == DlHitBig && d->view == DlViewCard);
}

// 0.6.4: the press feedback is drawn on touch down (see on_event), so the tap itself
// goes straight to its action and the feedback refresh overlaps the finger's hold.
static void on_tap(Desktop* d, DlHit hit) {
    switch (hit.kind) {
    case DlHitTile: tap_tile(d, hit.index); break;
    case DlHitStatusBar: desktop_go_home(d); break;
    case DlHitClose: desktop_back(d); break;
    case DlHitButton2: tap_button2(d); break;
    case DlHitPrev: turn_page(d, -1); break;
    case DlHitNext: turn_page(d, +1); break;
    case DlHitTab:
        if (d->view == DlViewSys && hit.index >= 0 && hit.index < DESKTOP_SYS_PAGES && hit.index != d->page) {
            d->page = hit.index;
            desktop_sys_load(d);
            desktop_redraw_page(d);
        }
        break;
    case DlHitRow:
        switch (d->view) {
        case DlViewMenu: desktop_menu_tap_row(d, hit.index); break;
        case DlViewScan: desktop_scan_tap_row(d, hit.index); break;
        case DlViewSettings: desktop_settings_tap_row(d, hit.index); break;
        case DlViewLock: desktop_lock_tap_row(d, hit.index); break;
        case DlViewOption: desktop_option_tap_row(d, hit.index); break;
        case DlViewSound: desktop_sound_tap_row(d, hit.index); break;
        case DlViewNet: desktop_net_tap_row(d, hit.index); break;
        case DlViewLink: desktop_link_tap_row(d, hit.index); break;
        default: break;
        }
        break;
    case DlHitBig: tap_big(d, hit.index); break;
    case DlHitShowHide: desktop_pass_toggle_hidden(d); break;
    case DlHitTimeUp: desktop_time_step(d, hit.index, +1); break;
    case DlHitTimeDown: desktop_time_step(d, hit.index, -1); break;
    case DlHitNoticeOk: notice_close(d, true); break;
    case DlHitNoticeCancel: notice_close(d, false); break;
    case DlHitLinkCancel: desktop_link_answer(d, false); break;
    case DlHitLinkAccept: desktop_link_answer(d, true); break;
    case DlHitKey:
    case DlHitNone:
    default: break;
    }
}

/* ---- Events ---- */

static void on_minute(Desktop* d) {
    if (d->app_running || d->notice_open || d->link_open) return;
    if (d->view == DlViewTime) {
        desktop_time_minute(d);
        return;
    }
    if (d->view == DlViewSettings) {
        char sig[sizeof d->settings_sig];
        desktop_settings_signature(d, sig, sizeof sig);
        if (strcmp(sig, d->settings_sig) != 0) desktop_redraw_page(d);
        return;
    }
    if (d->view != DlViewHome) return;
    char time_text[sizeof d->clock_time];
    char date_text[sizeof d->clock_date];
    const bool valid = desktop_clock_texts(time_text, sizeof time_text, date_text, sizeof date_text);
    if (valid != d->clock_valid) {
        desktop_redraw_page(d);
        return;
    }
    if (strcmp(time_text, d->clock_time) == 0 && strcmp(date_text, d->clock_date) == 0) return;
    desktop_draw_clock(d);
    const DlRect area = DL_CLOCK_AREA;
    desktop_present(FcRefreshFast, &area);
}

/// Length of the status part of desktop_net_signature(): up to its 7th '|'.
static size_t net_status_len(const char* sig) {
    int bars = 0;
    size_t i = 0;
    for (; sig[i] != '\0'; i++) {
        if (sig[i] == '|' && ++bars == 7) break;
    }
    return i;
}

static void on_status(Desktop* d, bool apps_changed) {
    if (d->app_running) return;
    char bar[sizeof d->bar_sig];
    desktop_bar_signature(bar, sizeof bar);
    const bool bar_changed = strcmp(bar, d->bar_sig) != 0;
    bool page_changed = false;
    switch (d->view) {
    case DlViewHome: {
        char tiles[sizeof d->tiles_sig];
        char sub[sizeof d->home_sub_sig];
        desktop_tiles_signature(tiles, sizeof tiles);
        desktop_home_sub_signature(sub, sizeof sub);
        const bool tiles_changed = strcmp(tiles, d->tiles_sig) != 0;
        const bool sub_changed = strcmp(sub, d->home_sub_sig) != 0;
        page_changed = tiles_changed || sub_changed;
        if (page_changed && !d->notice_open && !d->link_open) {
            // Each changed block gets its own Page refresh on its own area (the bar
            // is at the top and the tiles at the bottom: a union would be the whole
            // screen). The rest of the panel is not touched (2026-12-16).
            if (tiles_changed) {
                desktop_draw_tiles(d);
                const DlRect area = DL_TILE_ROW_AREA;
                desktop_present(FcRefreshPage, &area);
            }
            if (sub_changed) {
                desktop_draw_home_sub(d);
                const DlRect area = DL_HOME_SUB_AREA;
                desktop_present(FcRefreshPage, &area);
            }
            if (bar_changed) {
                desktop_draw_bar(d);
                const DlRect area = DL_BAR_AREA;
                desktop_present(FcRefreshPage, &area);
            }
            return;
        }
        break;
    }
    case DlViewSettings:
    case DlViewLink: {
        char sig[sizeof d->settings_sig];
        desktop_settings_signature(d, sig, sizeof sig);
        page_changed = strcmp(sig, d->settings_sig) != 0;
        break;
    }
    case DlViewMenu: page_changed = apps_changed || desktop_card_state() != d->drawn_card; break;
    case DlViewCard:
        page_changed = apps_changed || desktop_card_state() != d->drawn_card;
        if (page_changed) desktop_card_load(d);
        break;
    case DlViewNet: {
        char net[sizeof d->net_sig];
        desktop_net_signature(net, sizeof net);
        page_changed = strcmp(net, d->net_sig) != 0 || desktop_net_buttons() != d->drawn_mask;
        if (page_changed && !d->notice_open && !d->link_open) {
            // 2026-12-16: refresh only the part of the network page that changed.
            // The signature is 7 status fields, then the auto-connect flag and the
            // saved list. A status change touches the card, the buttons and the saved
            // rows (current-network marker); the auto flag adds its row. The title
            // bar, header and footer are never refreshed here.
            const size_t n_new = net_status_len(net);
            const size_t n_old = net_status_len(d->net_sig);
            const bool tail_changed = strcmp(net + n_new, d->net_sig + n_old) != 0;
            desktop_draw_all(d);  // records the new signature and button mask
            const int top = tail_changed ? DL_NET_AUTO_ROW.y : DL_NET_CARD.y;
            const int bottom = DL_NET_SAVED_ROW_Y0 + DL_NET_SAVED_ROWS * DL_NET_SAVED_ROW_H;
            const DlRect area = { 0, top, DL_SCREEN_W, bottom - top };
            desktop_present(FcRefreshPage, &area);
            if (bar_changed) {
                const DlRect bar = DL_BAR_AREA;
                desktop_present(FcRefreshPage, &bar);
            }
            return;
        }
        break;
    }
    case DlViewTime: {
        char net[sizeof d->net_sig];
        desktop_net_signature(net, sizeof net);
        page_changed = desktop_time_buttons() != d->drawn_mask || strcmp(net, d->net_sig) != 0;
        break;
    }
    default: break;
    }
    if (page_changed) {
        desktop_redraw_page(d);
    } else if (bar_changed) {
        desktop_draw_bar(d);
        const DlRect area = DL_BAR_AREA;
        desktop_present(FcRefreshPage, &area);
    }
}

/// M3: a setting changed (here or elsewhere): redraw a settings page that shows it.
static void on_settings(Desktop* d) {
    if (d->app_running) return;
    if (d->view == DlViewNet) {   // the auto-connect switch
        on_status(d, false);
        return;
    }
    if (d->view != DlViewSettings && d->view != DlViewLock && d->view != DlViewOption && d->view != DlViewSound &&
        d->view != DlViewLink) {
        return;
    }
    char sig[sizeof d->settings_sig];
    desktop_settings_signature(d, sig, sizeof sig);
    if (strcmp(sig, d->settings_sig) != 0) desktop_redraw_page(d);
}

static void on_home_key(Desktop* d) {
    if (d->app_running) return;
    if (d->link_open) {
        // M4: the middle key cancels a FCLink prompt, then goes home as usual.
        fc_link_prompt_reply(d->link.id, FcLinkAnswerCancel);
        d->link_open = false;
        if (!d->notice_open && d->view == DlViewHome) {
            desktop_redraw_page(d);
            return;
        }
    }
    if (!d->notice_open && d->view == DlViewHome) return;
    d->notice_open = false;
    d->notice_cancel = false;
    d->notice_action = NoticeActNone;
    if (d->notice_pending) {
        d->notice_pending = false;
        take_notice(d);
    }
    desktop_go_home(d);
}

static void on_back_key(Desktop* d) {
    if (d->app_running) return;
    if (d->link_open) {
        desktop_link_answer(d, false);  // M4: the left key cancels a FCLink prompt first
        return;
    }
    if (d->notice_open) {
        notice_close(d, false);
        return;
    }
    dl_press_reset(&d->press);
    desktop_back(d);
}

// 0.6.4: the finger left the button: put the page back under the feedback rectangle.
static void feedback_restore(Desktop* d) {
    if (!d->fb_down) return;
    d->fb_down = false;
    const DlRect r = d->fb_rect;
    desktop_draw_all(d);
    desktop_present(FcRefreshPage, &r);
}

static void on_touch_up(Desktop* d, const FcEvent* ev) {
    const DlPress before = d->press;
    const DlHitState st = desktop_hit_state(d);
    DlHit tap;
    const bool tapped = dl_press_up(&d->press, dl_hit_test(&st, ev->x, ev->y), &tap);
    if (before.down && before.hit.kind == DlHitKey) {
        desktop_pass_key_up(d, tapped ? tap.index : -1);
        return;
    }
    if (!tapped) {
        feedback_restore(d);
        return;
    }
    const uint32_t start = fc_app_millis();
    d->tap_ms = ev->time_ms != 0 ? ev->time_ms : start;
    const DlView from = d->view;
    on_tap(d, tap);
    // The action did not redraw the page (it changed only part of it, or nothing):
    // the feedback must not stay inverted.
    if (d->fb_down && !d->app_running) feedback_restore(d);
    d->fb_down = false;
    FC_LOGI(DESKTOP_TAG, "tap view=%d hit=%d.%d: queued %lu ms, handled %lu ms", (int)from, (int)tap.kind, tap.index,
            (unsigned long)(start - d->tap_ms), (unsigned long)(fc_app_millis() - start));
    d->tap_ms = 0;
}

static void on_event(Desktop* d, const FcEvent* ev) {
    // M5: an app started outside the menu (FCLink, the boot resume) owns the screen.
    if (!d->app_running && ev->type != FcSysEventAppExited && fc_loader_running()) {
        FC_LOGI(DESKTOP_TAG, "an app was started by the system");
        d->app_running = true;
        dl_press_reset(&d->press);
    }
    switch (ev->type) {
    case FcEventTouchDown:
        if (d->app_running) break;
        {
            const DlHitState st = desktop_hit_state(d);
            const DlHit hit = dl_hit_test(&st, ev->x, ev->y);
            dl_press_down(&d->press, hit);
            if (hit.kind == DlHitKey) desktop_pass_key_down(d, hit.index);
            if (wants_feedback(d, hit) && !d->fb_down) {
                // 0.6.4: feedback on the press itself, with the fast follow refresh.
                d->fb_rect = feedback_rect(d, hit);
                d->fb_down = true;
                frame_feedback(d->fb_rect);
            }
        }
        break;
    case FcEventTouchUp:
        if (d->app_running) break;
        on_touch_up(d, ev);
        break;
    case FcEventBack: on_back_key(d); break;
    case FcEventKeyShort:
    case FcEventKeyLong:
        break;
    case FcSysEventHome: on_home_key(d); break;
    case FcSysEventMinute: on_minute(d); break;
    case FcSysEventResume: on_minute(d); break;
    case FcSysEventStatus: on_status(d, false); break;
    case FcSysEventAppsChanged: on_status(d, true); break;
    case FcSysEventNet:
        if (!desktop_net_wait_event(d)) on_status(d, false);
        break;
    case FcSysEventCardTest: desktop_card_test_done(d); break;
    case FcSysEventSettings: on_settings(d); break;
    case FcSysEventLink:
        desktop_link_event(d);
        if (!d->link_open && d->view == DlViewLink) on_settings(d);  // paired count after a pairing
        break;
    case FcSysEventAppExited:
        FC_LOGI(DESKTOP_TAG, "app exited, back to home");
        d->app_running = false;
        enter_home(d, FcRefreshPage);
        break;
    case FcSysEventNotice:
        if (d->app_running || d->notice_open || d->link_open) {
            d->notice_pending = true;
        } else if (take_notice(d)) {
            dl_press_reset(&d->press);
            desktop_redraw_page(d);
        }
        break;
    default: break;
    }
    if (d->notice_pending && !d->app_running && !d->notice_open && !d->link_open) {
        d->notice_pending = false;
        if (take_notice(d)) desktop_redraw_page(d);
    }
}

static void desktop_begin(Desktop* d) {
    memset(d, 0, sizeof *d);
    dl_press_reset(&d->press);
    dl_kb_reset(&d->kb);
    d->kb_down = -1;
    d->set_group = -1;
    d->app_running = fc_loader_running();
    if (!d->app_running) enter_home(d, FcRefreshFull);
}

void desktop_run(void) {
    Desktop* d = &s_desk;
    desktop_begin(d);
    FC_LOGI(DESKTOP_TAG, "desktop running, %d apps", fc_apps_count());
    for (;;) {
        FcEvent ev;
        if (fc_desktop_next_event(&ev, 1000)) on_event(d, &ev);
    }
}
