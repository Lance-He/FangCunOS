/*
 * power service: lock and wake (M2 spec §6.3) by sleep tier with auto power-off
 * (M3 spec §4.1), shutdown spinner & word-cloud freeze frame.
 *
 * M4, rule of 2026-12-20: a lock and a sleep are separate steps, both decided
 * by the input thread (pos_power_decide in pos_link_logic.c):
 *   - pos_power_lock(): the lock page only. Remote input is refused, the power
 *     key unlocks; Wi-Fi, PicoLink and the app keep running.
 *   - pos_power_sleep(): PosSettingSleepAfterSec after the lock, the sleep tier
 *     (light / soft / off). Only this turns Wi-Fi off. A pickup from light sleep
 *     returns to "locked, online"; the key unlocks; the auto power-off budget
 *     counts sleep time only.
 * PC connection mode (PosPowerHoldLink): no idle lock and no sleep; the key still
 * locks (without sleeping). An update (PosPowerHoldOta): no lock at all.
 */
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"
#include "pos_hal_board.h"
#include "pos_hal_power.h"
#include "pos_hal_storage.h"
#include "pos_m22_logic.h"
#include "pos_power_logic.h"
#include "pos_services.h"
#include "pos_shutdown_page.h"
#include "pos_svc_internal.h"
#include "pos_svc_util.h"
#include "pos_ui_sys.h"

static const char* TAG = POS_SVC_TAG;

// Official APP_LOCK_IGNORE_BOOT_MS: the press that booted / woke the device is not a lock request.
#define KEY_IGNORE_MS 2000u
#define KEY_RELEASE_WAIT_MS 800u
#define SHUTDOWN_APP_WAIT_MS 3000u
#define SHUTDOWN_KEY_RELEASE_MS 5000u

#define LOCK_APP_WAIT_MS 3000u

_Static_assert((int)PosPowerModeLight == (int)PosHalSleepLight && (int)PosPowerModeSoft == (int)PosHalSleepSoft &&
                   (int)PosPowerModeOff == (int)PosHalSleepOff,
               "PosPowerMode must match PosHalSleepMode");

static uint32_t s_ignore_until_ms;

// M4 holds, lock state.
static portMUX_TYPE s_hold_mux = portMUX_INITIALIZER_UNLOCKED;
static int s_holds[3];                 // indexed by PosPowerHold
static volatile bool s_locked;         // lock page up, or locking / sleeping / shutting down

void pos_power_hold(PosPowerHold kind) {
    if (kind != PosPowerHoldLink && kind != PosPowerHoldOta) return;
    portENTER_CRITICAL(&s_hold_mux);
    s_holds[kind]++;
    portEXIT_CRITICAL(&s_hold_mux);
}

void pos_power_release(PosPowerHold kind) {
    if (kind != PosPowerHoldLink && kind != PosPowerHoldOta) return;
    portENTER_CRITICAL(&s_hold_mux);
    if (s_holds[kind] > 0) s_holds[kind]--;
    portEXIT_CRITICAL(&s_hold_mux);
}

bool pos_power_hold_active(PosPowerHold kind) {
    if (kind != PosPowerHoldLink && kind != PosPowerHoldOta) return false;
    portENTER_CRITICAL(&s_hold_mux);
    const bool held = s_holds[kind] > 0;
    portEXIT_CRITICAL(&s_hold_mux);
    return held;
}

bool pos_power_is_locked(void) { return s_locked; }

// The lock timeout now lives in the settings service (pos_settings.c, M3 §2).
void pos_power_init(void) { s_ignore_until_ms = pos_svc_millis() + KEY_IGNORE_MS; }

bool pos_power_key_ignored(uint32_t now_ms) { return (int32_t)(now_ms - s_ignore_until_ms) < 0; }

static void center_text(PosCanvas* c, int y, int size, PosFontStyle style, uint8_t gray, const char* text) {
    const int w = pos_text_width(size, style, text);
    pos_text_draw(c, (POS_SVC_SCREEN_W - w) / 2, y, size, style, gray, text);
}

static void draw_side_key_notch(PosCanvas* c) {
    pos_canvas_fill_rect(c, POS_SIDE_NOTCH_ECHO_X, POS_SIDE_NOTCH_ECHO_Y, POS_SIDE_NOTCH_ECHO_W,
                         POS_SIDE_NOTCH_ECHO_H, POS_SIDE_NOTCH_ECHO_GRAY);
    pos_canvas_round_rect(c, POS_SIDE_NOTCH_X, POS_SIDE_NOTCH_Y, POS_SIDE_NOTCH_W * 2, POS_SIDE_NOTCH_H,
                          POS_SIDE_NOTCH_RADIUS, 0, POS_GRAY_BLACK);
    pos_canvas_fill_rect(c, POS_SIDE_NOTCH_RIDGE_X, POS_SIDE_NOTCH_RIDGE_Y, POS_SIDE_NOTCH_RIDGE_W,
                         POS_SIDE_NOTCH_RIDGE_H, POS_GRAY_WHITE);
}

// PC connection mode mark (M4): a small monitor, drawn with canvas primitives.
static void draw_pc_icon(PosCanvas* c, int x, int y) {
    pos_canvas_round_rect(c, x, y, 34, 22, 3, 3, POS_GRAY_BLACK);
    pos_canvas_fill_rect(c, x + 15, y + 22, 4, 5, POS_GRAY_BLACK);
    pos_canvas_fill_rect(c, x + 8, y + 27, 18, 3, POS_GRAY_BLACK);
}

#define LOCK_HEADER_AREA ((PosRect){ 0, 0, POS_SVC_SCREEN_W, 96 })
#define LOCK_PC_ICON_X 160
#define LOCK_PC_ICON_Y 46

static void draw_lock_header(PosCanvas* c) {
    pos_canvas_fill_rect(c, 0, 0, POS_SVC_SCREEN_W, 92, POS_GRAY_WHITE);
    // Subtle editorial header: "PicoOS" left (PC mark next to it), battery right, hairline rule.
    pos_text_draw_box(c, (PosRect){ 48, 46, 200, 32 }, 24, PosFontBold, 5, PosAlignLeft, "PicoOS");
    if (pos_power_hold_active(PosPowerHoldLink)) draw_pc_icon(c, LOCK_PC_ICON_X, LOCK_PC_ICON_Y);
    PosSysStatus st;
    pos_sys_status(&st);
    char batt[32];
    if (pos_shutdown_battery_text(st.battery_valid, st.battery_percent, batt, sizeof(batt))) {
        pos_text_draw_box(c, (PosRect){ 380, 46, 256, 32 }, 24, PosFontRegular, 5, PosAlignRight, batt);
    }
    pos_canvas_fill_rect(c, 48, 92, POS_SVC_SCREEN_W - 96, 2, 11);
}

// hint: the line at the bottom (how to get back).
static void draw_lock_page(PosCanvas* c, const char* hint) {
    pos_canvas_clear(c, POS_GRAY_WHITE);
    draw_lock_header(c);

    // Hero clock and date
    uint32_t now = 0;
    if (pos_status_local_time(&now)) {
        char hhmm[8];
        char date[40];
        pos_format_hhmm(hhmm, sizeof(hhmm), now);
        pos_format_date(date, sizeof(date), now);
        center_text(c, 300, 156, PosFontBold, POS_GRAY_BLACK, hhmm);
        center_text(c, 494, 36, PosFontRegular, 3, date);
    } else {
        center_text(c, 348, 108, PosFontBold, POS_GRAY_BLACK, "PicoOS");
    }

    // Minimalist padlock icon
    const int cx = POS_SVC_SCREEN_W / 2;
    const int cy = 670;
    pos_canvas_circle(c, cx, cy - 22, 14, 4, POS_GRAY_BLACK);
    pos_canvas_fill_rect(c, cx - 24, cy - 12, 48, 38, POS_GRAY_WHITE);
    pos_canvas_round_rect(c, cx - 24, cy - 12, 48, 38, 9, 4, POS_GRAY_BLACK);
    pos_canvas_circle(c, cx, cy + 5, 4, 0, POS_GRAY_BLACK);
    pos_canvas_fill_rect(c, cx - 2, cy + 7, 4, 8, POS_GRAY_BLACK);

    center_text(c, 738, 38, PosFontBold, POS_GRAY_BLACK, "已锁屏");

    // Bottom wake hint pill
    pos_canvas_round_rect(c, (POS_SVC_SCREEN_W - 280) / 2, 1084, 280, 62, 31, 2, 8);
    pos_text_draw_box(c, (PosRect){ (POS_SVC_SCREEN_W - 280) / 2, 1084, 280, 62 }, 26, PosFontRegular, 4,
                      PosAlignCenter, hint);
    draw_side_key_notch(c);
}

static void remount_card(void);

// Lock state (input thread only, apart from s_locked).
static PosGuiClient s_lock_prev;   // owner before the lock
static PosAutoOff s_off;           // auto power-off budget: only sleep time counts
static const char* s_notice;       // a failed soft / off sleep: shown after the unlock

// Soft sleep / power-off (M3 spec §4.1, steps 2-7; step 1, Wi-Fi off, is done by
// the caller). Returns only when the PMU did not cut power.
static esp_err_t sleep_host_off(const char* why, PosPowerMode mode) {
    // The panel keeps this frame without power, so clear it fully first.
    draw_lock_page(pos_gui_canvas(PosGuiSystem), pos_power_lock_hint(mode));
    (void)pos_gui_show_clear_full(PosGuiSystem);
    // M5 (spec §5): the app in front before the lock is started again at the next boot.
    pos_app_resume_note_sleep(mode == PosPowerModeSoft ? PosResumeSleepSoft : PosResumeSleepOff,
                              s_lock_prev == PosGuiApp && pos_loader_running());
    // Close the app as the middle key does; no restart when it hangs (as shutdown).
    (void)pos_loader_exit_and_wait("sleep", LOCK_APP_WAIT_MS);
    pos_app_guard_flush();  // M5: a hang just counted lands before the power goes
    pos_card_speed_stop(2000);
    // Logged before the call: the HAL unmounts the card on the way down.
    pos_evlog("sleep reason=%s tier=%s", why, pos_power_mode_tag(mode));
    // A key still held could switch the device straight back on.
    (void)pos_hal_power_wait_key_release(SHUTDOWN_KEY_RELEASE_MS);
    return pos_hal_power_sleep((PosHalSleepMode)mode, false, NULL);
}

// One light sleep until the power key, a pickup or the auto power-off budget.
// The time asleep counts against the budget; a pickup that uses it up is the timer.
static PosHalWake sleep_light(void) {
    (void)pos_hal_power_wait_key_release(KEY_RELEASE_WAIT_MS);
    const bool pickup = pos_hal_board_info()->imu_ready && pos_setting_get(PosSettingPickupWake) != 0;
    const uint32_t mark = pos_svc_millis();
    PosHalWake wake = PosHalWakeNone;
    const esp_err_t err = pos_hal_power_sleep_timed(PosHalSleepLight, pickup, pos_auto_off_timeout_ms(&s_off), &wake);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "M2: light sleep failed: %s", esp_err_to_name(err));
        return PosHalWakeNone;
    }
    pos_auto_off_add(&s_off, pos_svc_millis() - mark);
    if (wake == PosHalWakePickup && pos_auto_off_due(&s_off)) wake = PosHalWakeTimer;
    return wake;
}

static const char* wake_tag(PosHalWake wake) {
    switch (wake) {
        case PosHalWakeKey: return "key";
        case PosHalWakeTimer: return "timer";
        case PosHalWakePickup: return "pickup";
        default: return "none";
    }
}

// Where the screen goes after an unlock / a failed shutdown.
static PosGuiClient back_owner(PosGuiClient prev) {
    const PosGuiClient back = (prev == PosGuiApp && !pos_loader_running()) ? PosGuiDesktop : prev;
    return back == PosGuiSystem ? PosGuiDesktop : back;
}

static void post_resume(void) {
    PosEvent ev = { 0 };
    ev.type = PosEventResume;
    ev.time_ms = pos_svc_millis();
    pos_loader_post(&ev);
    pos_desktop_post_sys(PosSysEventResume);
}

void pos_power_lock(const char* why) {
    if (pos_power_hold_active(PosPowerHoldOta)) return;  // M4: never during an update
    if (s_locked) return;
    s_lock_prev = pos_gui_owner();
    if (s_lock_prev == PosGuiSystem) return;  // a system page is up (shutdown): not now
    s_locked = true;
    s_notice = NULL;
    pos_link_prompt_system_close("lock");  // M4: a pairing / OTA prompt ends with the lock
    // M3.4: only a lock the user asked for makes a sound (not the idle auto-lock).
    if (strcmp(why, "key") == 0) pos_sound_cue_wait(PosSoundLock, 400);
    pos_evlog("lock reason=%s pc=%d", why, pos_power_hold_active(PosPowerHoldLink) ? 1 : 0);
    // M4: only the lock page; Wi-Fi, PicoLink and the app keep running until the sleep.
    draw_lock_page(pos_gui_canvas(PosGuiSystem), "按电源键解锁");
    (void)pos_gui_show_page(PosGuiSystem);
    pos_auto_off_start(&s_off, pos_setting_get(PosSettingAutoOffMin));
}

void pos_power_unlock(const char* why) {
    if (!s_locked) return;
    pos_hal_power_drain_events();
    s_ignore_until_ms = pos_svc_millis() + KEY_IGNORE_MS;
    pos_evlog("unlock source=%s", why);
    pos_sound_cue(PosSoundUnlock);  // M3.4
    (void)pos_gui_show_page(back_owner(s_lock_prev));
    s_locked = false;
    if (s_notice != NULL) pos_notice_set(s_notice);
    s_notice = NULL;
    post_resume();
}

void pos_power_lock_header_refresh(void) {
    if (!s_locked || pos_gui_owner() != PosGuiSystem) return;
    PosCanvas* c = pos_gui_canvas(PosGuiSystem);
    if (c == NULL) return;
    draw_lock_header(c);
    const PosRect area = LOCK_HEADER_AREA;
    (void)pos_gui_update(PosGuiSystem, PosRefreshPage, &area);
}

bool pos_power_sleep(const char* why) {
    if (!s_locked) return false;
    const PosPowerMode mode = pos_power_tier_mode(pos_setting_get(PosSettingSleepTier));
    pos_net_stop(2000);  // M4: only the sleep turns Wi-Fi off (remembers if it was connected)

    if (mode != PosPowerModeLight) {
        const esp_err_t err = sleep_host_off(why, mode);
        // Still here: power-down failed. Card back first, so the log line lands on it.
        remount_card();
        pos_evlog("sleep tier=%s failed %s", pos_power_mode_tag(mode), esp_err_to_name(err));
        pos_app_resume_forget();  // M5: no cold start followed; a later boot must not resume
        s_notice = pos_power_fallback_notice(mode);  // the app is closed: we wake to the desktop
        s_lock_prev = PosGuiDesktop;
        draw_lock_page(pos_gui_canvas(PosGuiSystem), pos_power_lock_hint(PosPowerModeLight));
        (void)pos_gui_show_page(PosGuiSystem);
    } else {
        pos_evlog("sleep reason=%s tier=%s", why, pos_power_mode_tag(PosPowerModeLight));
    }

    const PosHalWake wake = sleep_light();
    pos_hal_power_drain_events();
    s_ignore_until_ms = pos_svc_millis() + KEY_IGNORE_MS;
    pos_status_sync_clock();
    pos_evlog("wake source=%s", wake_tag(wake));

    if (wake == PosHalWakeTimer) {
        // Auto power-off. Returns only when the PMU did not cut power; then the
        // desktop is back with the failure notice.
        pos_power_shutdown(PosShutdownIdle);
        s_locked = false;
        pos_desktop_post_sys(PosSysEventResume);
        pos_net_on_wake();
        return false;
    }
    pos_net_on_wake();  // M4: Wi-Fi back as before the sleep, locked or not
    if (wake == PosHalWakePickup) return true;  // M4: back to "locked, online"; the sleep clock restarts
    pos_power_unlock("key");
    return false;
}

/* ---- Shutdown (spinner + cleared word-cloud freeze frame) ---- */

static void center_box(PosCanvas* c, int y, int size, PosFontStyle style, uint8_t gray, const char* text) {
    pos_text_draw_box(c, (PosRect){ 0, (int16_t)y, POS_SVC_SCREEN_W, (int16_t)size }, size, style, gray,
                      PosAlignCenter, text);
}

static void draw_shutdown_head(PosCanvas* c) {
    pos_canvas_clear(c, POS_GRAY_WHITE);
    center_box(c, POS_SD_TITLE_Y, POS_SD_TITLE_SIZE, PosFontBold, POS_GRAY_BLACK, "PicoOS");
    pos_canvas_fill_rect(c, (POS_SVC_SCREEN_W - POS_SD_RULE_W) / 2, POS_SD_RULE_Y, POS_SD_RULE_W, POS_SD_RULE_H,
                         POS_GRAY_BLACK);
}

static void draw_shutdown_spinner(PosCanvas* c, int step) {
    const PosSdRect a = pos_shutdown_spinner_area(POS_SVC_SCREEN_W);
    pos_canvas_fill_rect(c, a.x, a.y, a.w, a.h, POS_GRAY_WHITE);
    const int cx = POS_SVC_SCREEN_W / 2;
    const int cy = POS_SD_SPIN_CY;
    // Thin black guide circle + bold rotating black arc: sharp under Fast (B&W) waveform.
    pos_canvas_circle(c, cx, cy, POS_SD_SPIN_TRACK_R, POS_SD_SPIN_TRACK_THICK, POS_GRAY_BLACK);
    for (int dy = -POS_SD_SPIN_R; dy <= POS_SD_SPIN_R; dy++) {
        for (int dx = -POS_SD_SPIN_R; dx <= POS_SD_SPIN_R; dx++) {
            if (pos_shutdown_spinner_arc_pixel(dx, dy, step)) {
                pos_canvas_pixel(c, cx + dx, cy + dy, POS_GRAY_BLACK);
            }
        }
    }
}

static void step_shutdown_spinner(PosCanvas* c, int step) {
    draw_shutdown_spinner(c, step);
    const PosSdRect a = pos_shutdown_spinner_area(POS_SVC_SCREEN_W);
    const PosRect area = { (int16_t)a.x, (int16_t)a.y, (int16_t)a.w, (int16_t)a.h };
    (void)pos_gui_update(PosGuiSystem, PosRefreshFast, &area);
}

static void draw_shutdown_busy(PosCanvas* c) {
    draw_shutdown_head(c);
    center_box(c, POS_SD_BUSY_Y, POS_SD_BUSY_SIZE, PosFontRegular, POS_SD_BUSY_GRAY, POS_SD_TEXT_BUSY);
    draw_shutdown_spinner(c, 0);
    draw_side_key_notch(c);
}

static void draw_word(PosCanvas* c, const PosSdWord* w) {
    const PosFontStyle style = w->bold ? PosFontBold : PosFontRegular;
    if (w->pill) {
        const int tw = pos_text_width(w->size, style, w->text);
        const int pw = tw + 2 * POS_SD_CLOUD_PILL_PAD_X;
        const int ph = w->size + 2 * POS_SD_CLOUD_PILL_PAD_Y;
        pos_canvas_round_rect(c, w->x, w->y, pw, ph, POS_SD_CLOUD_PILL_RAD, 0, POS_GRAY_BLACK);
        pos_text_draw_box(c, (PosRect){ w->x, w->y, (int16_t)pw, (int16_t)ph }, w->size, style, POS_GRAY_WHITE,
                          PosAlignCenter, w->text);
        return;
    }
    if (w->centered) {
        center_box(c, w->y, w->size, style, w->gray, w->text);
        return;
    }
    pos_text_draw(c, w->x, w->y, w->size, style, w->gray, w->text);
}

static void draw_shutdown_done(PosCanvas* c, PosShutdownReason reason) {
    pos_canvas_clear(c, POS_GRAY_WHITE);

    // Subtle editorial header
    center_box(c, POS_SD_CLOUD_TOP_Y, POS_SD_CLOUD_TOP_SIZE, PosFontBold, POS_SD_CLOUD_TOP_GRAY,
               "2026 · PICOOS · INK");
    pos_canvas_fill_rect(c, POS_SD_CLOUD_RULE_X, POS_SD_CLOUD_TOP_RULE_Y, POS_SD_CLOUD_RULE_W, 2, 10);

    // Decorative accent dots
    int ndots = 0;
    const PosSdDot* dots = pos_shutdown_dots(&ndots);
    for (int i = 0; i < ndots; i++) {
        pos_canvas_circle(c, dots[i].cx, dots[i].cy, dots[i].r, 0, dots[i].gray);
    }

    // Word cloud
    int nwords = 0;
    const PosSdWord* words = pos_shutdown_words(&nwords);
    for (int i = 0; i < nwords; i++) draw_word(c, &words[i]);

    // Subtle footer with battery and wake hint
    pos_canvas_fill_rect(c, POS_SD_CLOUD_RULE_X, POS_SD_CLOUD_BOT_RULE_Y, POS_SD_CLOUD_RULE_W, 2, 10);
    PosSysStatus st;
    pos_sys_status(&st);
    char batt[32];
    char line1[64];
    if (pos_shutdown_battery_text(st.battery_valid, st.battery_percent, batt, sizeof(batt))) {
        snprintf(line1, sizeof(line1), "PicoOS · %s · %s", POS_SD_TEXT_DONE, batt);
    } else {
        snprintf(line1, sizeof(line1), "PicoOS · %s", POS_SD_TEXT_DONE);
    }
    center_box(c, POS_SD_DONE_Y, POS_SD_DONE_SIZE, PosFontRegular, POS_SD_DONE_GRAY, line1);
    const bool strong = pos_shutdown_hint_strong(reason);
    const uint8_t hint_gray = strong ? POS_GRAY_BLACK : POS_SD_HINT_GRAY;
    const PosFontStyle hint_style = strong ? PosFontBold : PosFontRegular;
    center_box(c, POS_SD_HINT_Y, POS_SD_HINT_SIZE, hint_style, hint_gray, pos_shutdown_hint(reason));
    draw_side_key_notch(c);
}

static void remount_card(void) {
    PosHalCardInfo info;
    memset(&info, 0, sizeof(info));
    const esp_err_t ierr = pos_hal_storage_info(&info);
    if (ierr != ESP_OK) {
        ESP_LOGW(TAG, "M2: card info after failed shutdown: %s", esp_err_to_name(ierr));
        return;
    }
    if (info.present && !info.mounted && !info.needs_format) {
        const esp_err_t err = pos_hal_storage_mount();
        if (err != ESP_OK) ESP_LOGW(TAG, "M2: card remount: %s", esp_err_to_name(err));
        (void)pos_hal_storage_info(&info);
    }
    pos_status_set_card(info.present, info.mounted, info.needs_format, info.capacity_bytes, info.free_bytes);
}

void pos_power_shutdown(PosShutdownReason reason) {
    // M4: an update in progress is dropped (the old firmware stays the boot image).
    pos_ota_abort();
    const bool was_locked = s_locked;
    s_locked = true;
    pos_link_prompt_system_close("shutdown");
    const PosGuiClient owner = pos_gui_owner();
    const PosGuiClient prev = owner;
    pos_evlog("shutdown reason=%s", pos_shutdown_reason_tag(reason));
    // M5 (spec §5): power key, low battery, auto power-off: nothing is resumed.
    pos_app_resume_forget();
    pos_net_stop(2000);
    PosCanvas* c = pos_gui_canvas(PosGuiSystem);
    draw_shutdown_busy(c);
    (void)pos_gui_show_page(PosGuiSystem);

    int step = 1;
    step_shutdown_spinner(c, step++);

    // 1: close the app as the middle key does; no restart when it hangs.
    (void)pos_loader_exit_and_wait("shutdown", SHUTDOWN_APP_WAIT_MS);
    pos_app_guard_flush();  // M5: before the card and the power go
    step_shutdown_spinner(c, step++);

    // 2: land the card writes (the official sync).
    pos_card_speed_stop(2000);
    const esp_err_t uerr = pos_hal_storage_unmount();
    if (uerr != ESP_OK) ESP_LOGW(TAG, "M2: shutdown unmount: %s", esp_err_to_name(uerr));
    PosHalCardInfo info;
    memset(&info, 0, sizeof(info));
    (void)pos_hal_storage_info(&info);
    pos_status_set_card(info.present, false, false, 0, 0);
    step_shutdown_spinner(c, step++);

    // Finish a full 360-degree spin before clearing to the freeze frame.
    while (step < POS_SD_SPIN_STEPS) step_shutdown_spinner(c, step++);

    // Final frame: clear the screen first, then present the word-cloud freeze frame from white.
    draw_shutdown_done(c, reason);
    (void)pos_gui_show_clear_full(PosGuiSystem);
    // M3.4: after the last frame, before power-off. Silent for the unattended auto power-off.
    if (reason != PosShutdownIdle) pos_sound_cue_wait(PosSoundShutdown, 3000);

    // A key still held could switch the device straight back on.
    (void)pos_hal_power_wait_key_release(SHUTDOWN_KEY_RELEASE_MS);
    const esp_err_t err = pos_hal_power_sleep(PosHalSleepOff, false, NULL);

    // Still here: the PMU did not cut power.
    remount_card();
    pos_evlog("shutdown failed %s", esp_err_to_name(err));
    pos_hal_power_drain_events();
    s_ignore_until_ms = pos_svc_millis() + KEY_IGNORE_MS;
    (void)pos_gui_show_page(back_owner(prev));
    s_locked = was_locked && reason == PosShutdownIdle;  // the auto power-off returns into the lock code
    pos_notice_set(POS_SD_TEXT_FAILED);
}
