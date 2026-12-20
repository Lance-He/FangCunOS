/*
 * input service (M2 spec §6.2): one thread at the highest priority. It waits for
 * the touch interrupt (50 ms at most), turns touch reports into screen / key
 * gestures and dispatches them, polls PMU events every 200 ms and the card every
 * 500 ms, ticks the minute, and starts the lock (§6.3) on the power key or after
 * the configured idle timeout (default 5 minutes) without touches and keys.
 * M4 (2026-12-20): the lock and the later sleep are separate steps, decided here
 * by pos_power_decide(); PC connection mode and updates hold both off.
 *
 * M4: remote key presses and taps (pos_input_inject_*) are queued and dispatched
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
#include "pos_hal_board.h"
#include "pos_hal_power.h"
#include "pos_hal_storage.h"
#include "pos_hal_touch.h"
#include "pos_input_logic.h"
#include "pos_link_logic.h"
#include "pos_power_logic.h"
#include "pos_svc_internal.h"
#include "pos_svc_util.h"
#include "pos_thread.h"

static const char* TAG = POS_SVC_TAG;

#define LOOP_WAIT_MS 50u
#define PMU_POLL_MS 200u
#define CARD_POLL_MS 500u
#define BATTERY_POLL_MS 5000u
#define CLOCK_TICK_MS 1000u
#define CLOCK_RESYNC_MS (10u * 60u * 1000u)
#define MAX_PMU_EVENTS_PER_POLL 8
#define INJECT_WAIT_MS 2000u    // a full remote queue: the link's worker waits this long
#define INJECT_POLL_MS 10u

static PosThread* s_thread;
static PosInputLogic s_logic;
static PosPowerClock s_clock;         // M4: idle and sleep clocks (pos_power_decide)
static bool s_pc_mode;                // M4: PosPowerHoldLink, as last seen
static PosMinuteTracker s_minute;
static PosBattGuard s_batt_guard;      // M3 §4.2
static bool s_batt_valid;              // last battery reading, for the PMU battery events
static uint8_t s_batt_pct;
static PosHalCharge s_batt_charge = PosHalChargeUnknown;

// M4 remote input, filled by the link's threads.
static portMUX_TYPE s_inject_mux = portMUX_INITIALIZER_UNLOCKED;
static PosInjectQueue s_inject;

// Queue one remote press, waiting (on the link's thread) while the queue is full.
// Rechecks the lock on every try, so a press never lands after the device locked.
static esp_err_t inject(bool tap, int a, int b) {
    const uint32_t start = pos_svc_millis();
    for (;;) {
        if (pos_power_is_locked()) return ESP_ERR_INVALID_STATE;
        portENTER_CRITICAL(&s_inject_mux);
        const esp_err_t err = tap ? pos_inject_tap(&s_inject, a, b) : pos_inject_key(&s_inject, a, b != 0);
        portEXIT_CRITICAL(&s_inject_mux);
        if (err != ESP_ERR_NO_MEM) return err;
        if (pos_ms_elapsed(pos_svc_millis(), start, INJECT_WAIT_MS)) {
            ESP_LOGW(TAG, "M4: remote %s refused, queue full for %u ms", tap ? "tap" : "key", (unsigned)INJECT_WAIT_MS);
            return err;
        }
        vTaskDelay(pdMS_TO_TICKS(INJECT_POLL_MS));
    }
}

esp_err_t pos_input_inject_key(PosLinkKey key, bool long_press) {
    if (key < PosLinkKeyLeft || key > PosLinkKeyRight) return ESP_ERR_INVALID_ARG;
    return inject(false, (int)key, long_press ? 1 : 0);
}

esp_err_t pos_input_inject_tap(int x, int y) {
    if (x < 0 || y < 0 || x >= POS_LINK_SCREEN_W || y >= POS_LINK_SCREEN_H) return ESP_ERR_INVALID_ARG;
    return inject(true, x, y);
}

// Front-queue slots the next remote item needs (0: none queued).
static int inject_need(void) {
    portENTER_CRITICAL(&s_inject_mux);
    const int need = pos_inject_next_need(&s_inject);
    portEXIT_CRITICAL(&s_inject_mux);
    return need;
}

static bool inject_take(PosInputOut* out) {
    portENTER_CRITICAL(&s_inject_mux);
    const bool got = pos_inject_pop(&s_inject, out);
    portEXIT_CRITICAL(&s_inject_mux);
    return got;
}

// M4: nothing reaches the front while the device is locked (or locking) or an
// update runs (its progress page has no buttons).
static bool input_blocked(void) { return pos_power_is_locked() || pos_ota_active(); }

/* ---- Dispatch ---- */

static void to_front(const PosEvent* ev) {
    if (pos_loader_running()) {
        pos_loader_post(ev);
    } else {
        pos_desktop_post(ev);
    }
}

_Static_assert((int)PosHalKeyLeft == POS_INPUT_KEY_LEFT && (int)PosHalKeyMiddle == POS_INPUT_KEY_MIDDLE &&
                   (int)PosHalKeyRight == POS_INPUT_KEY_RIGHT,
               "key indices in pos_input_logic.h");

static void dispatch(const PosInputOut* o, uint32_t now) {
    PosEvent ev = { 0 };
    ev.time_ms = now;
    switch (o->kind) {
        case PosInputOutTouchDown:
        case PosInputOutTouchMove:
        case PosInputOutTouchUp:
            ev.type = o->kind == PosInputOutTouchDown   ? PosEventTouchDown
                      : o->kind == PosInputOutTouchMove ? PosEventTouchMove
                                                        : PosEventTouchUp;
            ev.x = o->x;
            ev.y = o->y;
            if (o->kind == PosInputOutTouchDown) pos_sound_cue(PosSoundKey);  // M3.4: checks key_click itself
            to_front(&ev);
            return;
        default:
            break;
    }
    // Keys (M2.3 spec §1): left short = Back, middle = home / app exit, right = the app's.
    const PosKeyRoute r = pos_input_route_key(o, pos_loader_running());
    if (r.kind != PosKeyRouteNone) pos_sound_cue(PosSoundKey);  // M3.4: checks key_click itself
    switch (r.kind) {
        case PosKeyRouteAppExit:
            pos_loader_request_exit("key");
            return;
        case PosKeyRouteDesktopHome:
            pos_desktop_post_sys(PosSysEventHome);
            return;
        case PosKeyRouteFront:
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
    return s_batt_valid && (s_batt_charge == PosHalChargeCharging || s_batt_charge == PosHalChargeFull);
}

// periodic: the BATTERY_POLL_MS poll (the only one that counts for the
// empty-battery fallback). Returns PosBattActShutdown when the fallback fires.
static PosBattAction poll_battery(bool periodic) {
    static bool s_known;
    static PosHalPowerStatus s_last;
    PosHalPowerStatus st;
    const bool valid = pos_hal_power_status(&st) == ESP_OK && st.valid;
    const uint8_t pct = valid ? (uint8_t)((st.soc_permille + 5u) / 10u) : 0;
    s_batt_valid = valid;
    s_batt_pct = pct;
    s_batt_charge = valid ? st.charge : PosHalChargeUnknown;
    PosBattAction act = PosBattActNone;
    if (periodic) {
        act = pos_batt_poll(&s_batt_guard, valid, pct, batt_on_power(), valid && st.charge == PosHalChargeNone);
    } else if (batt_on_power()) {
        (void)pos_batt_poll(&s_batt_guard, valid, pct, true, false);  // re-arm only; no fallback count
    }
    const bool changed = !s_known || valid != s_last.valid || (valid && (pct != (s_last.soc_permille + 5u) / 10u ||
                                                                          st.charge != s_last.charge));
    if (!changed) return act;
    s_known = true;
    s_last = st;
    s_last.valid = valid;
    pos_status_set_battery(valid, pct, valid && st.charge == PosHalChargeCharging, valid && st.charge == PosHalChargeFull);
    pos_desktop_post_sys(PosSysEventStatus);
    return act;
}

static void battery_low(void) {
    if (pos_batt_low_event(&s_batt_guard, batt_on_power()) != PosBattActNotice) return;
    pos_evlog("battery low pct=%u", (unsigned)s_batt_pct);
    pos_notice_set(POS_BATT_TEXT_LOW);  // posts PosSysEventNotice
    pos_sound_cue(PosSoundBatteryLow);  // M3.4: replaces the notice cue
}

// True: shut down (PosShutdownBattery).
static bool battery_critical(void) {
    if (pos_batt_critical_event(&s_batt_guard, batt_on_power()) == PosBattActShutdown) return true;
    pos_evlog("battery critical pct=%u (charging)", (unsigned)s_batt_pct);
    return false;
}

// *shutdown: -1 none, else a PosShutdownReason (M2.1 spec §2.1).
static void poll_pmu(uint32_t now, bool* lock_requested, int* shutdown) {
    PosHalPowerEvent ev;
    for (int i = 0; i < MAX_PMU_EVENTS_PER_POLL && pos_hal_power_next_event(&ev); i++) {
        switch (ev.type) {
            case PosHalPowerEventKeyShort:
                if (pos_power_key_ignored(now)) {
                    ESP_LOGI(TAG, "M2: power key ignored (boot / wake window)");
                } else {
                    *lock_requested = true;
                }
                break;
            case PosHalPowerEventKeyLong:
                // The long press that booted / woke the device is not a request either.
                if (pos_power_key_ignored(now)) {
                    ESP_LOGI(TAG, "M2: power key long ignored (boot / wake window)");
                } else if (*shutdown < 0) {
                    *shutdown = (int)PosShutdownKey;
                }
                break;
            case PosHalPowerEventShutdownRequested:
                *shutdown = (int)PosShutdownPmu;
                break;
            case PosHalPowerEventKeyForceOff:
                pos_evlog("power force-off: card unmounted");
                (void)pos_hal_storage_unmount();
                pos_status_set_card(true, false, false, 0, 0);
                break;
            case PosHalPowerEventChargeChanged:
                (void)poll_battery(false);
                break;
            case PosHalPowerEventBatteryLow:
                (void)poll_battery(false);
                battery_low();
                break;
            case PosHalPowerEventBatteryCritical:
                (void)poll_battery(false);
                if (battery_critical() && *shutdown < 0) *shutdown = (int)PosShutdownBattery;
                break;
            default:
                break;
        }
    }
}

static void poll_card(void) {
    static bool s_was_present;
    static bool s_started;
    PosHalCardInfo info;
    if (pos_hal_storage_info(&info) == ESP_ERR_NOT_FINISHED) return;
    if (!s_started) {
        s_started = true;
        s_was_present = info.present;
        return;
    }
    if (info.present == s_was_present) return;
    s_was_present = info.present;
    if (info.present) {
        const esp_err_t err = pos_hal_storage_mount();
        (void)pos_hal_storage_info(&info);
        pos_status_set_card(info.present, info.mounted, info.needs_format, info.capacity_bytes, info.free_bytes);
        pos_evlog("card inserted mounted=%d err=%s", info.mounted ? 1 : 0, esp_err_to_name(err));
    } else {
        pos_status_set_card(false, false, false, 0, 0);
        pos_evlog("card removed");
        if (pos_loader_running()) pos_loader_request_exit("card");
    }
    (void)pos_apps_rescan();
    pos_desktop_post_sys(PosSysEventAppsChanged);
    pos_desktop_post_sys(PosSysEventStatus);
}

static void tick_clock(uint32_t now) {
    uint32_t t = 0;
    const bool valid = pos_status_local_time(&t);
    if (pos_minute_tick(&s_minute, valid, t, now)) pos_desktop_post_sys(PosSysEventMinute);
}

/* ---- Thread ---- */

static int32_t input_thread(void* ctx) {
    (void)ctx;
    pos_input_logic_init(&s_logic);
    pos_batt_guard_init(&s_batt_guard);
    const bool touch = pos_hal_touch_ready();
    if (!touch) ESP_LOGW(TAG, "M2: touch not ready; keys and screen disabled");
    bool touched = false;
    int tx = 0, ty = 0, tkey = POS_INPUT_KEY_NONE;
    uint32_t now = pos_svc_millis();
    uint32_t last_pmu = now, last_card = now, last_batt = now - BATTERY_POLL_MS, last_clock = now, last_sync = now;
    pos_power_clock_reset(&s_clock, now);

    for (;;) {
        bool irq = false;
        if (touch) {
            irq = pos_hal_touch_wait_irq(LOOP_WAIT_MS);
        } else {
            vTaskDelay(pdMS_TO_TICKS(LOOP_WAIT_MS));
        }
        now = pos_svc_millis();

        if (touch && (irq || pos_input_logic_active(&s_logic))) {
            PosHalTouch t;
            if (pos_hal_touch_read(&t) == ESP_OK) {
                touched = t.touched && t.count > 0;
                if (touched) {
                    tx = t.points[0].x;
                    ty = t.points[0].y;
                    tkey = t.key == PosHalKeyNone ? POS_INPUT_KEY_NONE : (int)t.key;
                }
            }
        }
        PosInputOut out[2];
        const int n = pos_input_logic_step(&s_logic, now, touched, tx, ty, tkey, out);
        const bool blocked = input_blocked();
        for (int i = 0; i < n; i++) {
            if (!blocked) dispatch(&out[i], now);
        }
        if (n > 0 || touched) s_clock.idle_since_ms = now;
        // M4: remote presses, after the finger's (a real touch wins the race).
        // Only as much as the front can take now; the rest waits for the next pass.
        PosInputOut remote;
        for (int need = inject_need(); need > 0; need = inject_need()) {
            if (input_blocked()) {
                while (inject_take(&remote)) {
                }  // never unlocks; dropped while locked or during an update
                break;
            }
            if (pos_loader_queue_room() < need) break;
            for (int k = 0; k < need && inject_take(&remote); k++) dispatch(&remote, now);
            s_clock.idle_since_ms = now;
        }

        bool lock_requested = false;
        int shutdown = -1;
        if (pos_ms_elapsed(now, last_pmu, PMU_POLL_MS)) {
            last_pmu = now;
            poll_pmu(now, &lock_requested, &shutdown);
        }
        if (shutdown < 0 && pos_ms_elapsed(now, last_batt, BATTERY_POLL_MS)) {
            last_batt = now;
            if (poll_battery(true) == PosBattActShutdown) {
                pos_evlog("battery empty pct=%u", (unsigned)s_batt_pct);
                shutdown = (int)PosShutdownBattery;
            }
        }
        if (shutdown >= 0) {
            // Returns only when the PMU did not cut power.
            pos_power_shutdown((PosShutdownReason)shutdown);
            pos_input_logic_init(&s_logic);
            touched = false;
            now = pos_svc_millis();
            s_clock.idle_since_ms = now;
            last_pmu = last_card = last_clock = now;
            last_batt = now - BATTERY_POLL_MS;
            last_sync = now;
            continue;
        }
        if (pos_ms_elapsed(now, last_card, CARD_POLL_MS)) {
            last_card = now;
            poll_card();
        }
        if (pos_ms_elapsed(now, last_sync, CLOCK_RESYNC_MS)) {
            last_sync = now;
            pos_status_sync_clock();
        }
        if (pos_ms_elapsed(now, last_clock, CLOCK_TICK_MS)) {
            last_clock = now;
            tick_clock(now);
        }
        pos_loader_poll();
        pos_net_poll();
        pos_link_sys_poll(now);  // M4: prompt expiry, scheduled restart
        pos_ota_poll(now);       // M4: crash-counter reset

        // M4 (rule of 2026-12-20): lock and sleep are separate (pos_power_decide).
        const bool pc_mode = pos_power_hold_active(PosPowerHoldLink);
        if (pc_mode != s_pc_mode) {
            // PC connection mode changed: the status bar icon (desktop) and the lock page header.
            s_pc_mode = pc_mode;
            ESP_LOGI(TAG, "M4: PC connection mode %s", pc_mode ? "on" : "off");
            pos_desktop_post_sys(PosSysEventStatus);
            pos_power_lock_header_refresh();
        }
        const PosPowerIn power_in = {
            .now_ms = now,
            .lock_timeout_ms = pos_lock_timeout_get() * 1000u,
            .sleep_after_ms = pos_setting_get(PosSettingSleepAfterSec) * 1000u,
            .locked = pos_power_is_locked(),
            .key_pressed = lock_requested,
            .finger_down = pos_input_logic_active(&s_logic),
            .pc_mode = pc_mode,
            .ota_held = pos_power_hold_active(PosPowerHoldOta),
            .prompt_shown = pos_link_prompt_showing(),
        };
        const PosPowerAct act = pos_power_decide(&power_in, &s_clock);
        if (lock_requested && power_in.ota_held) ESP_LOGI(TAG, "M4: lock ignored, update in progress");
        switch (act) {
            case PosPowerActLockKey:
            case PosPowerActLockIdle:
                pos_power_lock(act == PosPowerActLockKey ? "key" : "idle");
                break;
            case PosPowerActUnlock:
                pos_power_unlock("key");
                break;
            case PosPowerActSleep:
                (void)pos_power_sleep("timer");  // blocks while asleep
                break;
            default:
                break;
        }
        if (act != PosPowerActNone) {
            // Whatever the finger did before is over; both clocks start again.
            pos_input_logic_init(&s_logic);
            touched = false;
            now = pos_svc_millis();
            pos_power_clock_reset(&s_clock, now);
            if (act == PosPowerActSleep) {
                last_pmu = last_card = last_clock = now;
                last_batt = now - BATTERY_POLL_MS;
                last_sync = now;
            }
        }
    }
    return 0;
}

esp_err_t pos_input_start(void) {
    if (s_thread != NULL) return ESP_OK;
    const PosThreadConfig cfg = {
        .name = "input",
        .stack_size = 8192,
        .priority = PosPriorityHighest,
        .core = POS_CORE_ANY,
        .app_id = POS_APP_NONE,
    };
    s_thread = pos_thread_start(&cfg, input_thread, NULL);
    return s_thread != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}
