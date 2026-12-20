/*
 * power service: lock and wake (M2 spec §6.3) by sleep tier with auto power-off
 * (M3 spec §4.1), shutdown spinner & word-cloud freeze frame.
 *
 * M4, rule of 2026-12-20: a lock and a sleep are separate steps, both decided
 * by the input thread (fc_power_decide in fc_link_logic.c):
 *   - fc_power_lock(): the lock page only. Remote input is refused, the power
 *     key unlocks; Wi-Fi, FCLink and the app keep running.
 *   - fc_power_sleep(): FcSettingSleepAfterSec after the lock, the sleep tier
 *     (light / soft / off). Only this turns Wi-Fi off. A pickup from light sleep
 *     returns to "locked, online"; the key unlocks; the auto power-off budget
 *     counts sleep time only.
 * PC connection mode (FcPowerHoldLink): no idle lock and no sleep; the key still
 * locks (without sleeping). An update (FcPowerHoldOta): no lock at all.
 */
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"
#include "fc_hal_diag.h"
#include "fc_hal_board.h"
#include "fc_hal_power.h"
#include "fc_hal_storage.h"
#include "fc_m22_logic.h"
#include "fc_power_logic.h"
#include "fc_services.h"
#include "fc_shutdown_page.h"
#include "fc_svc_internal.h"
#include "fc_svc_util.h"
#include "fc_ui_sys.h"

static const char* TAG = FC_SVC_TAG;

// Official APP_LOCK_IGNORE_BOOT_MS: the press that booted / woke the device is not a lock request.
#define KEY_IGNORE_MS 2000u
#define KEY_RELEASE_WAIT_MS 800u
#define SHUTDOWN_APP_WAIT_MS 3000u
#define SHUTDOWN_KEY_RELEASE_MS 5000u

#define LOCK_APP_WAIT_MS 3000u

_Static_assert((int)FcPowerModeLight == (int)FcHalSleepLight && (int)FcPowerModeSoft == (int)FcHalSleepSoft &&
                   (int)FcPowerModeOff == (int)FcHalSleepOff,
               "FcPowerMode must match FcHalSleepMode");

static uint32_t s_ignore_until_ms;

// M4 holds, lock state.
static portMUX_TYPE s_hold_mux = portMUX_INITIALIZER_UNLOCKED;
static int s_holds[3];                 // indexed by FcPowerHold
static volatile bool s_locked;         // lock page up, or locking / sleeping / shutting down

void fc_power_hold(FcPowerHold kind) {
    if (kind != FcPowerHoldLink && kind != FcPowerHoldOta) return;
    portENTER_CRITICAL(&s_hold_mux);
    s_holds[kind]++;
    portEXIT_CRITICAL(&s_hold_mux);
}

void fc_power_release(FcPowerHold kind) {
    if (kind != FcPowerHoldLink && kind != FcPowerHoldOta) return;
    portENTER_CRITICAL(&s_hold_mux);
    if (s_holds[kind] > 0) s_holds[kind]--;
    portEXIT_CRITICAL(&s_hold_mux);
}

bool fc_power_hold_active(FcPowerHold kind) {
    if (kind != FcPowerHoldLink && kind != FcPowerHoldOta) return false;
    portENTER_CRITICAL(&s_hold_mux);
    const bool held = s_holds[kind] > 0;
    portEXIT_CRITICAL(&s_hold_mux);
    return held;
}

bool fc_power_is_locked(void) { return s_locked; }

// The lock timeout now lives in the settings service (fc_settings.c, M3 §2).
void fc_power_init(void) { s_ignore_until_ms = fc_svc_millis() + KEY_IGNORE_MS; }

bool fc_power_key_ignored(uint32_t now_ms) { return (int32_t)(now_ms - s_ignore_until_ms) < 0; }

static void center_text(FcCanvas* c, int y, int size, FcFontStyle style, uint8_t gray, const char* text) {
    const int w = fc_text_width(size, style, text);
    fc_text_draw(c, (FC_SVC_SCREEN_W - w) / 2, y, size, style, gray, text);
}

static void draw_side_key_notch(FcCanvas* c) {
    fc_canvas_fill_rect(c, FC_SIDE_NOTCH_ECHO_X, FC_SIDE_NOTCH_ECHO_Y, FC_SIDE_NOTCH_ECHO_W,
                         FC_SIDE_NOTCH_ECHO_H, FC_SIDE_NOTCH_ECHO_GRAY);
    fc_canvas_round_rect(c, FC_SIDE_NOTCH_X, FC_SIDE_NOTCH_Y, FC_SIDE_NOTCH_W * 2, FC_SIDE_NOTCH_H,
                          FC_SIDE_NOTCH_RADIUS, 0, FC_GRAY_BLACK);
    fc_canvas_fill_rect(c, FC_SIDE_NOTCH_RIDGE_X, FC_SIDE_NOTCH_RIDGE_Y, FC_SIDE_NOTCH_RIDGE_W,
                         FC_SIDE_NOTCH_RIDGE_H, FC_GRAY_WHITE);
}

// PC connection mode mark (M4): a small monitor, drawn with canvas primitives.
static void draw_pc_icon(FcCanvas* c, int x, int y) {
    fc_canvas_round_rect(c, x, y, 34, 22, 3, 3, FC_GRAY_BLACK);
    fc_canvas_fill_rect(c, x + 15, y + 22, 4, 5, FC_GRAY_BLACK);
    fc_canvas_fill_rect(c, x + 8, y + 27, 18, 3, FC_GRAY_BLACK);
}

#define LOCK_HEADER_AREA ((FcRect){ 0, 0, FC_SVC_SCREEN_W, 96 })
#define LOCK_PC_ICON_X 160
#define LOCK_PC_ICON_Y 46

static void draw_lock_header(FcCanvas* c) {
    fc_canvas_fill_rect(c, 0, 0, FC_SVC_SCREEN_W, 92, FC_GRAY_WHITE);
    // Subtle editorial header: "FangCunOS" left (PC mark next to it), battery right, hairline rule.
    fc_text_draw_box(c, (FcRect){ 48, 46, 200, 32 }, 24, FcFontBold, 5, FcAlignLeft, "FangCunOS");
    if (fc_power_hold_active(FcPowerHoldLink)) draw_pc_icon(c, LOCK_PC_ICON_X, LOCK_PC_ICON_Y);
    FcSysStatus st;
    fc_sys_status(&st);
    char batt[32];
    if (fc_shutdown_battery_text(st.battery_valid, st.battery_percent, batt, sizeof(batt))) {
        fc_text_draw_box(c, (FcRect){ 380, 46, 256, 32 }, 24, FcFontRegular, 5, FcAlignRight, batt);
    }
    fc_canvas_fill_rect(c, 48, 92, FC_SVC_SCREEN_W - 96, 2, 11);
}

// hint: the line at the bottom (how to get back).
static void draw_lock_page(FcCanvas* c, const char* hint) {
    fc_canvas_clear(c, FC_GRAY_WHITE);
    draw_lock_header(c);

    // Hero clock and date
    uint32_t now = 0;
    if (fc_status_local_time(&now)) {
        char hhmm[8];
        char date[40];
        fc_format_hhmm(hhmm, sizeof(hhmm), now);
        fc_format_date(date, sizeof(date), now);
        center_text(c, 300, 156, FcFontBold, FC_GRAY_BLACK, hhmm);
        center_text(c, 494, 36, FcFontRegular, 3, date);
    } else {
        center_text(c, 348, 108, FcFontBold, FC_GRAY_BLACK, "FangCunOS");
    }

    // Minimalist padlock icon
    const int cx = FC_SVC_SCREEN_W / 2;
    const int cy = 670;
    fc_canvas_circle(c, cx, cy - 22, 14, 4, FC_GRAY_BLACK);
    fc_canvas_fill_rect(c, cx - 24, cy - 12, 48, 38, FC_GRAY_WHITE);
    fc_canvas_round_rect(c, cx - 24, cy - 12, 48, 38, 9, 4, FC_GRAY_BLACK);
    fc_canvas_circle(c, cx, cy + 5, 4, 0, FC_GRAY_BLACK);
    fc_canvas_fill_rect(c, cx - 2, cy + 7, 4, 8, FC_GRAY_BLACK);

    center_text(c, 738, 38, FcFontBold, FC_GRAY_BLACK, "已锁屏");

    // Bottom wake hint pill
    fc_canvas_round_rect(c, (FC_SVC_SCREEN_W - 280) / 2, 1084, 280, 62, 31, 2, 8);
    fc_text_draw_box(c, (FcRect){ (FC_SVC_SCREEN_W - 280) / 2, 1084, 280, 62 }, 26, FcFontRegular, 4,
                      FcAlignCenter, hint);
    draw_side_key_notch(c);
}

static void remount_card(void);

// Lock state (input thread only, apart from s_locked).
static FcGuiClient s_lock_prev;   // owner before the lock
static FcAutoOff s_off;           // auto power-off budget: only sleep time counts
static const char* s_notice;       // a failed soft / off sleep: shown after the unlock

// Soft sleep / power-off (M3 spec §4.1, steps 2-7; step 1, Wi-Fi off, is done by
// the caller). Returns only when the PMU did not cut power.
static esp_err_t sleep_host_off(const char* why, FcPowerMode mode) {
    // The panel keeps this frame without power, so clear it fully first.
    draw_lock_page(fc_gui_canvas(FcGuiSystem), fc_power_lock_hint(mode));
    (void)fc_gui_show_clear_full(FcGuiSystem);
    // M5 (spec §5): the app in front before the lock is started again at the next boot.
    fc_app_resume_note_sleep(mode == FcPowerModeSoft ? FcResumeSleepSoft : FcResumeSleepOff,
                              s_lock_prev == FcGuiApp && fc_loader_running());
    // Close the app as the middle key does; no restart when it hangs (as shutdown).
    (void)fc_loader_exit_and_wait("sleep", LOCK_APP_WAIT_MS);
    fc_app_guard_flush();  // M5: a hang just counted lands before the power goes
    fc_card_speed_stop(2000);
    // Logged before the call: the HAL unmounts the card on the way down.
    fc_evlog("sleep reason=%s tier=%s", why, fc_power_mode_tag(mode));
    // A key still held could switch the device straight back on.
    (void)fc_hal_power_wait_key_release(SHUTDOWN_KEY_RELEASE_MS);
    return fc_hal_power_sleep((FcHalSleepMode)mode, false, NULL);
}

// One light sleep until the power key, a pickup or the auto power-off budget.
// The time asleep counts against the budget; a pickup that uses it up is the timer.
static FcHalWake sleep_light(void) {
    (void)fc_hal_power_wait_key_release(KEY_RELEASE_WAIT_MS);
    const bool pickup = fc_hal_board_info()->imu_ready && fc_setting_get(FcSettingPickupWake) != 0;
    const uint32_t mark = fc_svc_millis();
    FcHalWake wake = FcHalWakeNone;
    fc_hal_crumb("lsleep>");  // 0.6.3 breadcrumbs (fc_hal_diag.h)
    const esp_err_t err = fc_hal_power_sleep_timed(FcHalSleepLight, pickup, fc_auto_off_timeout_ms(&s_off), &wake);
    fc_hal_crumb("lsleep<");
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "M2: light sleep failed: %s", esp_err_to_name(err));
        return FcHalWakeNone;
    }
    fc_auto_off_add(&s_off, fc_svc_millis() - mark);
    if (wake == FcHalWakePickup && fc_auto_off_due(&s_off)) wake = FcHalWakeTimer;
    return wake;
}

static const char* wake_tag(FcHalWake wake) {
    switch (wake) {
        case FcHalWakeKey: return "key";
        case FcHalWakeTimer: return "timer";
        case FcHalWakePickup: return "pickup";
        default: return "none";
    }
}

// Where the screen goes after an unlock / a failed shutdown.
static FcGuiClient back_owner(FcGuiClient prev) {
    const FcGuiClient back = (prev == FcGuiApp && !fc_loader_running()) ? FcGuiDesktop : prev;
    return back == FcGuiSystem ? FcGuiDesktop : back;
}

static void post_resume(void) {
    FcEvent ev = { 0 };
    ev.type = FcEventResume;
    ev.time_ms = fc_svc_millis();
    fc_loader_post(&ev);
    fc_desktop_post_sys(FcSysEventResume);
}

void fc_power_lock(const char* why) {
    if (fc_power_hold_active(FcPowerHoldOta)) return;  // M4: never during an update
    if (s_locked) return;
    s_lock_prev = fc_gui_owner();
    if (s_lock_prev == FcGuiSystem) return;  // a system page is up (shutdown): not now
    s_locked = true;
    s_notice = NULL;
    fc_link_prompt_system_close("lock");  // M4: a pairing / OTA prompt ends with the lock
    // M3.4: only a lock the user asked for makes a sound (not the idle auto-lock).
    if (strcmp(why, "key") == 0) fc_sound_cue_wait(FcSoundLock, 400);
    fc_evlog("lock reason=%s pc=%d", why, fc_power_hold_active(FcPowerHoldLink) ? 1 : 0);
    fc_hal_crumb("lock>");
    // M4: only the lock page; Wi-Fi, FCLink and the app keep running until the sleep.
    draw_lock_page(fc_gui_canvas(FcGuiSystem), "按电源键解锁");
    (void)fc_gui_show_page(FcGuiSystem);
    fc_hal_crumb("lock<");
    fc_auto_off_start(&s_off, fc_setting_get(FcSettingAutoOffMin));
}

void fc_power_unlock(const char* why) {
    if (!s_locked) return;
    fc_hal_power_drain_events();
    s_ignore_until_ms = fc_svc_millis() + KEY_IGNORE_MS;
    fc_evlog("unlock source=%s", why);
    fc_hal_crumb("unlock>");
    fc_sound_cue(FcSoundUnlock);  // M3.4
    (void)fc_gui_show_page(back_owner(s_lock_prev));
    s_locked = false;
    if (s_notice != NULL) fc_notice_set(s_notice);
    s_notice = NULL;
    post_resume();
}

void fc_power_lock_header_refresh(void) {
    if (!s_locked || fc_gui_owner() != FcGuiSystem) return;
    FcCanvas* c = fc_gui_canvas(FcGuiSystem);
    if (c == NULL) return;
    fc_hal_crumb("lock hdr>");
    draw_lock_header(c);
    const FcRect area = LOCK_HEADER_AREA;
    (void)fc_gui_update(FcGuiSystem, FcRefreshPage, &area);
    fc_hal_crumb("lock hdr<");
}

bool fc_power_sleep(const char* why) {
    if (!s_locked) return false;
    const FcPowerMode mode = fc_power_tier_mode(fc_setting_get(FcSettingSleepTier));
    fc_hal_crumb("sleep net>");
    fc_net_stop(2000);  // M4: only the sleep turns Wi-Fi off (remembers if it was connected)
    fc_hal_crumb("sleep net<");

    if (mode != FcPowerModeLight) {
        const esp_err_t err = sleep_host_off(why, mode);
        // Still here: power-down failed. Card back first, so the log line lands on it.
        remount_card();
        fc_evlog("sleep tier=%s failed %s", fc_power_mode_tag(mode), esp_err_to_name(err));
        fc_app_resume_forget();  // M5: no cold start followed; a later boot must not resume
        s_notice = fc_power_fallback_notice(mode);  // the app is closed: we wake to the desktop
        s_lock_prev = FcGuiDesktop;
        draw_lock_page(fc_gui_canvas(FcGuiSystem), fc_power_lock_hint(FcPowerModeLight));
        (void)fc_gui_show_page(FcGuiSystem);
    } else {
        fc_evlog("sleep reason=%s tier=%s", why, fc_power_mode_tag(FcPowerModeLight));
    }

    const FcHalWake wake = sleep_light();
    fc_hal_power_drain_events();
    s_ignore_until_ms = fc_svc_millis() + KEY_IGNORE_MS;
    fc_status_sync_clock();
    fc_evlog("wake source=%s", wake_tag(wake));

    if (wake == FcHalWakeTimer) {
        // Auto power-off. Returns only when the PMU did not cut power; then the
        // desktop is back with the failure notice.
        fc_power_shutdown(FcShutdownIdle);
        s_locked = false;
        fc_desktop_post_sys(FcSysEventResume);
        fc_net_on_wake();
        return false;
    }
    fc_net_on_wake();  // M4: Wi-Fi back as before the sleep, locked or not
    if (wake == FcHalWakePickup) return true;  // M4: back to "locked, online"; the sleep clock restarts
    fc_power_unlock("key");
    return false;
}

/* ---- Shutdown (spinner + cleared word-cloud freeze frame) ---- */

static void center_box(FcCanvas* c, int y, int size, FcFontStyle style, uint8_t gray, const char* text) {
    fc_text_draw_box(c, (FcRect){ 0, (int16_t)y, FC_SVC_SCREEN_W, (int16_t)size }, size, style, gray,
                      FcAlignCenter, text);
}

static void draw_shutdown_head(FcCanvas* c) {
    fc_canvas_clear(c, FC_GRAY_WHITE);
    center_box(c, FC_SD_TITLE_Y, FC_SD_TITLE_SIZE, FcFontBold, FC_GRAY_BLACK, "方寸");
    fc_canvas_fill_rect(c, (FC_SVC_SCREEN_W - FC_SD_RULE_W) / 2, FC_SD_RULE_Y, FC_SD_RULE_W, FC_SD_RULE_H,
                         FC_GRAY_BLACK);
}

static void draw_shutdown_spinner(FcCanvas* c, int step) {
    const FcSdRect a = fc_shutdown_spinner_area(FC_SVC_SCREEN_W);
    fc_canvas_fill_rect(c, a.x, a.y, a.w, a.h, FC_GRAY_WHITE);
    const int cx = FC_SVC_SCREEN_W / 2;
    const int cy = FC_SD_SPIN_CY;
    // Thin black guide circle + bold rotating black arc: sharp under Fast (B&W) waveform.
    fc_canvas_circle(c, cx, cy, FC_SD_SPIN_TRACK_R, FC_SD_SPIN_TRACK_THICK, FC_GRAY_BLACK);
    for (int dy = -FC_SD_SPIN_R; dy <= FC_SD_SPIN_R; dy++) {
        for (int dx = -FC_SD_SPIN_R; dx <= FC_SD_SPIN_R; dx++) {
            if (fc_shutdown_spinner_arc_pixel(dx, dy, step)) {
                fc_canvas_pixel(c, cx + dx, cy + dy, FC_GRAY_BLACK);
            }
        }
    }
}

static void step_shutdown_spinner(FcCanvas* c, int step) {
    draw_shutdown_spinner(c, step);
    const FcSdRect a = fc_shutdown_spinner_area(FC_SVC_SCREEN_W);
    const FcRect area = { (int16_t)a.x, (int16_t)a.y, (int16_t)a.w, (int16_t)a.h };
    (void)fc_gui_update(FcGuiSystem, FcRefreshFast, &area);
}

static void draw_shutdown_busy(FcCanvas* c) {
    draw_shutdown_head(c);
    center_box(c, FC_SD_BUSY_Y, FC_SD_BUSY_SIZE, FcFontRegular, FC_SD_BUSY_GRAY, FC_SD_TEXT_BUSY);
    draw_shutdown_spinner(c, 0);
    draw_side_key_notch(c);
}

static void draw_word(FcCanvas* c, const FcSdWord* w) {
    const FcFontStyle style = w->bold ? FcFontBold : FcFontRegular;
    if (w->pill) {
        const int tw = fc_text_width(w->size, style, w->text);
        const int pw = tw + 2 * FC_SD_CLOUD_PILL_PAD_X;
        const int ph = w->size + 2 * FC_SD_CLOUD_PILL_PAD_Y;
        fc_canvas_round_rect(c, w->x, w->y, pw, ph, FC_SD_CLOUD_PILL_RAD, 0, FC_GRAY_BLACK);
        fc_text_draw_box(c, (FcRect){ w->x, w->y, (int16_t)pw, (int16_t)ph }, w->size, style, FC_GRAY_WHITE,
                          FcAlignCenter, w->text);
        return;
    }
    if (w->centered) {
        center_box(c, w->y, w->size, style, w->gray, w->text);
        return;
    }
    fc_text_draw(c, w->x, w->y, w->size, style, w->gray, w->text);
}

static void draw_shutdown_done(FcCanvas* c, FcShutdownReason reason) {
    fc_canvas_clear(c, FC_GRAY_WHITE);

    // Subtle editorial header
    center_box(c, FC_SD_CLOUD_TOP_Y, FC_SD_CLOUD_TOP_SIZE, FcFontBold, FC_SD_CLOUD_TOP_GRAY,
               "2026 · FANGCUNOS · INK");
    fc_canvas_fill_rect(c, FC_SD_CLOUD_RULE_X, FC_SD_CLOUD_TOP_RULE_Y, FC_SD_CLOUD_RULE_W, 2, 10);

    // Decorative accent dots
    int ndots = 0;
    const FcSdDot* dots = fc_shutdown_dots(&ndots);
    for (int i = 0; i < ndots; i++) {
        fc_canvas_circle(c, dots[i].cx, dots[i].cy, dots[i].r, 0, dots[i].gray);
    }

    // Word cloud
    int nwords = 0;
    const FcSdWord* words = fc_shutdown_words(&nwords);
    for (int i = 0; i < nwords; i++) draw_word(c, &words[i]);

    // Subtle footer with battery and wake hint
    fc_canvas_fill_rect(c, FC_SD_CLOUD_RULE_X, FC_SD_CLOUD_BOT_RULE_Y, FC_SD_CLOUD_RULE_W, 2, 10);
    FcSysStatus st;
    fc_sys_status(&st);
    char batt[32];
    char line1[64];
    if (fc_shutdown_battery_text(st.battery_valid, st.battery_percent, batt, sizeof(batt))) {
        snprintf(line1, sizeof(line1), "FangCunOS · %s · %s", FC_SD_TEXT_DONE, batt);
    } else {
        snprintf(line1, sizeof(line1), "FangCunOS · %s", FC_SD_TEXT_DONE);
    }
    center_box(c, FC_SD_DONE_Y, FC_SD_DONE_SIZE, FcFontRegular, FC_SD_DONE_GRAY, line1);
    const bool strong = fc_shutdown_hint_strong(reason);
    const uint8_t hint_gray = strong ? FC_GRAY_BLACK : FC_SD_HINT_GRAY;
    const FcFontStyle hint_style = strong ? FcFontBold : FcFontRegular;
    center_box(c, FC_SD_HINT_Y, FC_SD_HINT_SIZE, hint_style, hint_gray, fc_shutdown_hint(reason));
    draw_side_key_notch(c);
}

static void remount_card(void) {
    FcHalCardInfo info;
    memset(&info, 0, sizeof(info));
    const esp_err_t ierr = fc_hal_storage_info(&info);
    if (ierr != ESP_OK) {
        ESP_LOGW(TAG, "M2: card info after failed shutdown: %s", esp_err_to_name(ierr));
        return;
    }
    if (info.present && !info.mounted && !info.needs_format) {
        const esp_err_t err = fc_hal_storage_mount();
        if (err != ESP_OK) ESP_LOGW(TAG, "M2: card remount: %s", esp_err_to_name(err));
        (void)fc_hal_storage_info(&info);
    }
    fc_status_set_card(info.present, info.mounted, info.needs_format, info.capacity_bytes, info.free_bytes);
    fc_migrate_card();  // no-op unless the card still has /PicoOS
}

void fc_power_shutdown(FcShutdownReason reason) {
    // M4: an update in progress is dropped (the old firmware stays the boot image).
    fc_ota_abort();
    const bool was_locked = s_locked;
    s_locked = true;
    fc_link_prompt_system_close("shutdown");
    const FcGuiClient owner = fc_gui_owner();
    const FcGuiClient prev = owner;
    fc_evlog("shutdown reason=%s", fc_shutdown_reason_tag(reason));
    // M5 (spec §5): power key, low battery, auto power-off: nothing is resumed.
    fc_app_resume_forget();
    fc_net_stop(2000);
    FcCanvas* c = fc_gui_canvas(FcGuiSystem);
    draw_shutdown_busy(c);
    (void)fc_gui_show_page(FcGuiSystem);

    int step = 1;
    step_shutdown_spinner(c, step++);

    // 1: close the app as the middle key does; no restart when it hangs.
    (void)fc_loader_exit_and_wait("shutdown", SHUTDOWN_APP_WAIT_MS);
    fc_app_guard_flush();  // M5: before the card and the power go
    step_shutdown_spinner(c, step++);

    // 2: land the card writes (the official sync).
    fc_card_speed_stop(2000);
    const esp_err_t uerr = fc_hal_storage_unmount();
    if (uerr != ESP_OK) ESP_LOGW(TAG, "M2: shutdown unmount: %s", esp_err_to_name(uerr));
    FcHalCardInfo info;
    memset(&info, 0, sizeof(info));
    (void)fc_hal_storage_info(&info);
    fc_status_set_card(info.present, false, false, 0, 0);
    step_shutdown_spinner(c, step++);

    // Finish a full 360-degree spin before clearing to the freeze frame.
    while (step < FC_SD_SPIN_STEPS) step_shutdown_spinner(c, step++);

    // Final frame: clear the screen first, then present the word-cloud freeze frame from white.
    draw_shutdown_done(c, reason);
    (void)fc_gui_show_clear_full(FcGuiSystem);
    // M3.4: after the last frame, before power-off. Silent for the unattended auto power-off.
    if (reason != FcShutdownIdle) fc_sound_cue_wait(FcSoundShutdown, 3000);

    // A key still held could switch the device straight back on.
    (void)fc_hal_power_wait_key_release(SHUTDOWN_KEY_RELEASE_MS);
    const esp_err_t err = fc_hal_power_sleep(FcHalSleepOff, false, NULL);

    // Still here: the PMU did not cut power.
    remount_card();
    fc_evlog("shutdown failed %s", esp_err_to_name(err));
    fc_hal_power_drain_events();
    s_ignore_until_ms = fc_svc_millis() + KEY_IGNORE_MS;
    (void)fc_gui_show_page(back_owner(prev));
    s_locked = was_locked && reason == FcShutdownIdle;  // the auto power-off returns into the lock code
    fc_notice_set(FC_SD_TEXT_FAILED);
}
