/*
 * input service (M2 spec §6.2): one thread at the highest priority. It waits for
 * the touch interrupt (50 ms at most), turns touch reports into screen / key
 * gestures and dispatches them, polls PMU events every 200 ms and the card every
 * 500 ms, ticks the minute, and starts the lock (§6.3) on the power key or after
 * the configured idle timeout (default 5 minutes) without touches and keys.
 * M4 (2026-12-20): the lock and the later sleep are separate steps, decided here
 * by fc_power_decide(); PC connection mode and updates hold both off.
 * 0.6.4: PC connection mode also turns on the display's bulk-I/O scan prefill.
 *
 * M4: remote key presses and taps (fc_input_inject_*) are queued and dispatched
 * by this thread exactly like the physical ones (same routing, key click, idle
 * timer). While the lock page is up, or an update runs, neither kind reaches
 * the desktop or an app; a remote press never unlocks.
 * A burst is delayed, not dropped: the caller (a link worker, never the desktop)
 * waits up to INJECT_WAIT_MS for room in the remote queue, and this thread hands
 * a remote item on only when the front's event queue can take it whole (a tap's
 * down and up together). The desktop thread itself never waits for any of this.
 */
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fc_hal_board.h"
#include "fc_hal_display.h"
#include "fc_hal_power.h"
#include "fc_hal_storage.h"
#include "fc_hal_touch.h"
#include "fc_input_logic.h"
#include "fc_link_logic.h"
#include "fc_power_logic.h"
#include "fc_svc_internal.h"
#include "fc_svc_util.h"
#include "fc_thread.h"

static const char* TAG = FC_SVC_TAG;

#define LOOP_WAIT_MS 50u
#define PMU_POLL_MS 200u
#define CARD_POLL_MS 500u
#define BATTERY_POLL_MS 5000u
#define CLOCK_TICK_MS 1000u
#define CLOCK_RESYNC_MS (10u * 60u * 1000u)
#define MAX_PMU_EVENTS_PER_POLL 8
#define INJECT_WAIT_MS 2000u    // a full remote queue: the link's worker waits this long
#define INJECT_POLL_MS 10u

static FcThread* s_thread;
static FcInputLogic s_logic;
static FcPowerClock s_clock;         // M4: idle and sleep clocks (fc_power_decide)
static bool s_pc_mode;                // M4: FcPowerHoldLink, as last seen
static FcMinuteTracker s_minute;
static FcBattGuard s_batt_guard;      // M3 §4.2
static bool s_batt_valid;              // last battery reading, for the PMU battery events
static uint8_t s_batt_pct;
static FcHalCharge s_batt_charge = FcHalChargeUnknown;

// M4 remote input, filled by the link's threads.
static portMUX_TYPE s_inject_mux = portMUX_INITIALIZER_UNLOCKED;
static FcInjectQueue s_inject;

// Queue one remote press, waiting (on the link's thread) while the queue is full.
// Rechecks the lock on every try, so a press never lands after the device locked.
static esp_err_t inject(bool tap, int a, int b) {
    const uint32_t start = fc_svc_millis();
    for (;;) {
        if (fc_power_is_locked()) return ESP_ERR_INVALID_STATE;
        portENTER_CRITICAL(&s_inject_mux);
        const esp_err_t err = tap ? fc_inject_tap(&s_inject, a, b) : fc_inject_key(&s_inject, a, b != 0);
        portEXIT_CRITICAL(&s_inject_mux);
        if (err != ESP_ERR_NO_MEM) return err;
        if (fc_ms_elapsed(fc_svc_millis(), start, INJECT_WAIT_MS)) {
            ESP_LOGW(TAG, "M4: remote %s refused, queue full for %u ms", tap ? "tap" : "key", (unsigned)INJECT_WAIT_MS);
            return err;
        }
        vTaskDelay(pdMS_TO_TICKS(INJECT_POLL_MS));
    }
}

esp_err_t fc_input_inject_key(FcLinkKey key, bool long_press) {
    if (key < FcLinkKeyLeft || key > FcLinkKeyRight) return ESP_ERR_INVALID_ARG;
    return inject(false, (int)key, long_press ? 1 : 0);
}

esp_err_t fc_input_inject_tap(int x, int y) {
    if (x < 0 || y < 0 || x >= FC_LINK_SCREEN_W || y >= FC_LINK_SCREEN_H) return ESP_ERR_INVALID_ARG;
    return inject(true, x, y);
}

// Front-queue slots the next remote item needs (0: none queued).
static int inject_need(void) {
    portENTER_CRITICAL(&s_inject_mux);
    const int need = fc_inject_next_need(&s_inject);
    portEXIT_CRITICAL(&s_inject_mux);
    return need;
}

static bool inject_take(FcInputOut* out) {
    portENTER_CRITICAL(&s_inject_mux);
    const bool got = fc_inject_pop(&s_inject, out);
    portEXIT_CRITICAL(&s_inject_mux);
    return got;
}

// M4: nothing reaches the front while the device is locked (or locking) or an
// update runs (its progress page has no buttons).
static bool input_blocked(void) { return fc_power_is_locked() || fc_ota_active(); }

/* ---- Dispatch ---- */

static void to_front(const FcEvent* ev) {
    if (fc_loader_running()) {
        fc_loader_post(ev);
    } else {
        fc_desktop_post(ev);
    }
}

_Static_assert((int)FcHalKeyLeft == FC_INPUT_KEY_LEFT && (int)FcHalKeyMiddle == FC_INPUT_KEY_MIDDLE &&
                   (int)FcHalKeyRight == FC_INPUT_KEY_RIGHT,
               "key indices in fc_input_logic.h");

static void dispatch(const FcInputOut* o, uint32_t now) {
    FcEvent ev = { 0 };
    ev.time_ms = now;
    switch (o->kind) {
        case FcInputOutTouchDown:
        case FcInputOutTouchMove:
        case FcInputOutTouchUp:
            ev.type = o->kind == FcInputOutTouchDown   ? FcEventTouchDown
                      : o->kind == FcInputOutTouchMove ? FcEventTouchMove
                                                        : FcEventTouchUp;
            ev.x = o->x;
            ev.y = o->y;
            if (o->kind == FcInputOutTouchDown) fc_sound_cue(FcSoundKey);  // M3.4: checks key_click itself
            to_front(&ev);
            return;
        default:
            break;
    }
    // Keys (M2.3 spec §1): left short = Back, middle = home / app exit, right = the app's.
    const FcKeyRoute r = fc_input_route_key(o, fc_loader_running());
    if (r.kind != FcKeyRouteNone) fc_sound_cue(FcSoundKey);  // M3.4: checks key_click itself
    switch (r.kind) {
        case FcKeyRouteAppExit:
            fc_loader_request_exit("key");
            return;
        case FcKeyRouteDesktopHome:
            fc_desktop_post_sys(FcSysEventHome);
            return;
        case FcKeyRouteFront:
            ev.type = r.type;
            ev.key = r.key;
            to_front(&ev);
            return;
        default:
            return;
    }
}

/* ---- Periodic work ---- */

static bool batt_on_power(void) {
    return s_batt_valid && (s_batt_charge == FcHalChargeCharging || s_batt_charge == FcHalChargeFull);
}

// periodic: the BATTERY_POLL_MS poll (the only one that counts for the
// empty-battery fallback). Returns FcBattActShutdown when the fallback fires.
static FcBattAction poll_battery(bool periodic) {
    static bool s_known;
    static FcHalPowerStatus s_last;
    FcHalPowerStatus st;
    const bool valid = fc_hal_power_status(&st) == ESP_OK && st.valid;
    const uint8_t pct = valid ? (uint8_t)((st.soc_permille + 5u) / 10u) : 0;
    s_batt_valid = valid;
    s_batt_pct = pct;
    s_batt_charge = valid ? st.charge : FcHalChargeUnknown;
    FcBattAction act = FcBattActNone;
    if (periodic) {
        act = fc_batt_poll(&s_batt_guard, valid, pct, batt_on_power(), valid && st.charge == FcHalChargeNone);
    } else if (batt_on_power()) {
        (void)fc_batt_poll(&s_batt_guard, valid, pct, true, false);  // re-arm only; no fallback count
    }
    const bool changed = !s_known || valid != s_last.valid || (valid && (pct != (s_last.soc_permille + 5u) / 10u ||
                                                                          st.charge != s_last.charge));
    if (!changed) return act;
    s_known = true;
    s_last = st;
    s_last.valid = valid;
    fc_status_set_battery(valid, pct, valid && st.charge == FcHalChargeCharging, valid && st.charge == FcHalChargeFull);
    fc_desktop_post_sys(FcSysEventStatus);
    return act;
}

static void battery_low(void) {
    if (fc_batt_low_event(&s_batt_guard, batt_on_power()) != FcBattActNotice) return;
    fc_evlog("battery low pct=%u", (unsigned)s_batt_pct);
    fc_notice_set(FC_BATT_TEXT_LOW);  // posts FcSysEventNotice
    fc_sound_cue(FcSoundBatteryLow);  // M3.4: replaces the notice cue
}

// True: shut down (FcShutdownBattery).
static bool battery_critical(void) {
    if (fc_batt_critical_event(&s_batt_guard, batt_on_power()) == FcBattActShutdown) return true;
    fc_evlog("battery critical pct=%u (charging)", (unsigned)s_batt_pct);
    return false;
}

// *shutdown: -1 none, else a FcShutdownReason (M2.1 spec §2.1).
static void poll_pmu(uint32_t now, bool* lock_requested, int* shutdown) {
    FcHalPowerEvent ev;
    for (int i = 0; i < MAX_PMU_EVENTS_PER_POLL && fc_hal_power_next_event(&ev); i++) {
        switch (ev.type) {
            case FcHalPowerEventKeyShort:
                if (fc_power_key_ignored(now)) {
                    ESP_LOGI(TAG, "M2: power key ignored (boot / wake window)");
                } else {
                    *lock_requested = true;
                }
                break;
            case FcHalPowerEventKeyLong:
                // The long press that booted / woke the device is not a request either.
                if (fc_power_key_ignored(now)) {
                    ESP_LOGI(TAG, "M2: power key long ignored (boot / wake window)");
                } else if (*shutdown < 0) {
                    *shutdown = (int)FcShutdownKey;
                }
                break;
            case FcHalPowerEventShutdownRequested:
                *shutdown = (int)FcShutdownPmu;
                break;
            case FcHalPowerEventKeyForceOff:
                fc_evlog("power force-off: card unmounted");
                (void)fc_hal_storage_unmount();
                fc_status_set_card(true, false, false, 0, 0);
                break;
            case FcHalPowerEventChargeChanged:
                (void)poll_battery(false);
                break;
            case FcHalPowerEventBatteryLow:
                (void)poll_battery(false);
                battery_low();
                break;
            case FcHalPowerEventBatteryCritical:
                (void)poll_battery(false);
                if (battery_critical() && *shutdown < 0) *shutdown = (int)FcShutdownBattery;
                break;
            default:
                break;
        }
    }
}

static void poll_card(void) {
    static bool s_was_present;
    static bool s_started;
    FcHalCardInfo info;
    if (fc_hal_storage_info(&info) == ESP_ERR_NOT_FINISHED) return;
    if (!s_started) {
        s_started = true;
        s_was_present = info.present;
        return;
    }
    if (info.present == s_was_present) return;
    s_was_present = info.present;
    if (info.present) {
        const esp_err_t err = fc_hal_storage_mount();
        (void)fc_hal_storage_info(&info);
        fc_status_set_card(info.present, info.mounted, info.needs_format, info.capacity_bytes, info.free_bytes);
        fc_evlog("card inserted mounted=%d err=%s", info.mounted ? 1 : 0, esp_err_to_name(err));
        fc_migrate_card();  // a card last used by PicoOS
    } else {
        fc_status_set_card(false, false, false, 0, 0);
        fc_evlog("card removed");
        if (fc_loader_running()) fc_loader_request_exit("card");
    }
    (void)fc_apps_rescan();
    fc_desktop_post_sys(FcSysEventAppsChanged);
    fc_desktop_post_sys(FcSysEventStatus);
}

static void tick_clock(uint32_t now) {
    uint32_t t = 0;
    const bool valid = fc_status_local_time(&t);
    if (fc_minute_tick(&s_minute, valid, t, now)) fc_desktop_post_sys(FcSysEventMinute);
}

/* ---- Thread ---- */

static int32_t input_thread(void* ctx) {
    (void)ctx;
    fc_input_logic_init(&s_logic);
    fc_batt_guard_init(&s_batt_guard);
    const bool touch = fc_hal_touch_ready();
    if (!touch) ESP_LOGW(TAG, "M2: touch not ready; keys and screen disabled");
    bool touched = false;
    int tx = 0, ty = 0, tkey = FC_INPUT_KEY_NONE;
    uint32_t now = fc_svc_millis();
    uint32_t last_pmu = now, last_card = now, last_batt = now - BATTERY_POLL_MS, last_clock = now, last_sync = now;
    fc_power_clock_reset(&s_clock, now);

    for (;;) {
        bool irq = false;
        if (touch) {
            irq = fc_hal_touch_wait_irq(LOOP_WAIT_MS);
        } else {
            vTaskDelay(pdMS_TO_TICKS(LOOP_WAIT_MS));
        }
        now = fc_svc_millis();

        if (touch && (irq || fc_input_logic_active(&s_logic))) {
            FcHalTouch t;
            if (fc_hal_touch_read(&t) == ESP_OK) {
                touched = t.touched && t.count > 0;
                if (touched) {
                    tx = t.points[0].x;
                    ty = t.points[0].y;
                    tkey = t.key == FcHalKeyNone ? FC_INPUT_KEY_NONE : (int)t.key;
                }
            }
        }
        FcInputOut out[2];
        const int n = fc_input_logic_step(&s_logic, now, touched, tx, ty, tkey, out);
        const bool blocked = input_blocked();
        for (int i = 0; i < n; i++) {
            if (!blocked) dispatch(&out[i], now);
        }
        if (n > 0 || touched) s_clock.idle_since_ms = now;
        // M4: remote presses, after the finger's (a real touch wins the race).
        // Only as much as the front can take now; the rest waits for the next pass.
        FcInputOut remote;
        for (int need = inject_need(); need > 0; need = inject_need()) {
            if (input_blocked()) {
                while (inject_take(&remote)) {
                }  // never unlocks; dropped while locked or during an update
                break;
            }
            if (fc_loader_queue_room() < need) break;
            for (int k = 0; k < need && inject_take(&remote); k++) dispatch(&remote, now);
            s_clock.idle_since_ms = now;
        }

        bool lock_requested = false;
        int shutdown = -1;
        if (fc_ms_elapsed(now, last_pmu, PMU_POLL_MS)) {
            last_pmu = now;
            poll_pmu(now, &lock_requested, &shutdown);
        }
        if (shutdown < 0 && fc_ms_elapsed(now, last_batt, BATTERY_POLL_MS)) {
            last_batt = now;
            if (poll_battery(true) == FcBattActShutdown) {
                fc_evlog("battery empty pct=%u", (unsigned)s_batt_pct);
                shutdown = (int)FcShutdownBattery;
            }
        }
        if (shutdown >= 0) {
            // Returns only when the PMU did not cut power.
            fc_power_shutdown((FcShutdownReason)shutdown);
            fc_input_logic_init(&s_logic);
            touched = false;
            now = fc_svc_millis();
            s_clock.idle_since_ms = now;
            last_pmu = last_card = last_clock = now;
            last_batt = now - BATTERY_POLL_MS;
            last_sync = now;
            continue;
        }
        if (fc_ms_elapsed(now, last_card, CARD_POLL_MS)) {
            last_card = now;
            poll_card();
        }
        if (fc_ms_elapsed(now, last_sync, CLOCK_RESYNC_MS)) {
            last_sync = now;
            fc_status_sync_clock();
        }
        if (fc_ms_elapsed(now, last_clock, CLOCK_TICK_MS)) {
            last_clock = now;
            tick_clock(now);
        }
        fc_loader_poll();
        fc_net_poll();
        fc_link_sys_poll(now);  // M4: prompt expiry, scheduled restart
        fc_ota_poll(now);       // M4: crash-counter reset

        // M4 (rule of 2026-12-20): lock and sleep are separate (fc_power_decide).
        const bool pc_mode = fc_power_hold_active(FcPowerHoldLink);
        if (pc_mode != s_pc_mode) {
            // PC connection mode changed: the status bar icon (desktop) and the lock page header.
            s_pc_mode = pc_mode;
            ESP_LOGI(TAG, "M4: PC connection mode %s", pc_mode ? "on" : "off");
            // 0.6.4: like the official transfer page, keep the 127-line scan prefill
            // while the link carries traffic (screen mirror, uploads, updates), so a
            // refresh is not starved into the underrun fallback (clear + GC16 flash).
            fc_hal_display_set_bulk_io(pc_mode);
            fc_desktop_post_sys(FcSysEventStatus);
            fc_power_lock_header_refresh();
        }
        const FcPowerIn power_in = {
            .now_ms = now,
            .lock_timeout_ms = fc_lock_timeout_get() * 1000u,
            .sleep_after_ms = fc_setting_get(FcSettingSleepAfterSec) * 1000u,
            .locked = fc_power_is_locked(),
            .key_pressed = lock_requested,
            .finger_down = fc_input_logic_active(&s_logic),
            .pc_mode = pc_mode,
            .ota_held = fc_power_hold_active(FcPowerHoldOta),
            .prompt_shown = fc_link_prompt_showing(),
        };
        const FcPowerAct act = fc_power_decide(&power_in, &s_clock);
        if (lock_requested && power_in.ota_held) ESP_LOGI(TAG, "M4: lock ignored, update in progress");
        switch (act) {
            case FcPowerActLockKey:
            case FcPowerActLockIdle:
                fc_power_lock(act == FcPowerActLockKey ? "key" : "idle");
                break;
            case FcPowerActUnlock:
                fc_power_unlock("key");
                break;
            case FcPowerActSleep:
                (void)fc_power_sleep("timer");  // blocks while asleep
                break;
            default:
                break;
        }
        if (act != FcPowerActNone) {
            // Whatever the finger did before is over; both clocks start again.
            fc_input_logic_init(&s_logic);
            touched = false;
            now = fc_svc_millis();
            fc_power_clock_reset(&s_clock, now);
            if (act == FcPowerActSleep) {
                last_pmu = last_card = last_clock = now;
                last_batt = now - BATTERY_POLL_MS;
                last_sync = now;
            }
        }
    }
    return 0;
}

esp_err_t fc_input_start(void) {
    if (s_thread != NULL) return ESP_OK;
    const FcThreadConfig cfg = {
        .name = "input",
        .stack_size = 8192,
        .priority = FcPriorityHighest,
        .core = FC_CORE_ANY,
        .app_id = FC_APP_NONE,
    };
    s_thread = fc_thread_start(&cfg, input_thread, NULL);
    return s_thread != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}
