/*
 * pos_services internal declarations shared by the service modules.
 */
#pragma once

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "pos_api.h"
#include "pos_app_guard.h"
#include "pos_apps_scan.h"
#include "pos_input_logic.h"
#include "pos_link_sys.h"
#include "pos_services.h"
#include "pos_shutdown_page.h"
#include "pos_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Log tag of every service line (the acceptance log tag, as in M1).
#define POS_SVC_TAG "picoos"

#define POS_SVC_SCREEN_W 684
#define POS_SVC_SCREEN_H 1216

#define POS_SVC_APPS_DIR "/sdcard/PicoOS/apps"
#define POS_SVC_SYSTEM_DIR "/sdcard/PicoOS/system"

/// Owner tag of the thread that runs an app loaded from the card.
#define POS_SVC_APP_ID_EXTERNAL 1u

uint32_t pos_svc_millis(void);
void* pos_svc_psram_alloc(size_t size);
void pos_svc_psram_free(void* ptr);

/* ---- Event log (pos_eventlog.c), spec §6.7 ---- */

void pos_evlog_init(void);
/// One line: serial "M2: <text>", and "<uptime ms> <text>" appended to
/// /sdcard/PicoOS/system/events.log when the card is mounted. English only.
void pos_evlog(const char* format, ...) __attribute__((format(printf, 1, 2)));

/* ---- gui (pos_gui.c), spec §6.1 ---- */

typedef enum {
    PosGuiDesktop = 0,
    PosGuiApp = 1,
    PosGuiSystem = 2,
    PosGuiClientCount = 3,
} PosGuiClient;

esp_err_t pos_gui_init(void);
PosCanvas* pos_gui_canvas(PosGuiClient client);
/// The app canvas is created by the loader for each run; NULL detaches it.
void pos_gui_set_app_canvas(PosCanvas* canvas);
/// Show `client`'s canvas if it owns the screen; ESP_OK without drawing otherwise.
esp_err_t pos_gui_update(PosGuiClient client, PosRefresh mode, const PosRect* area);
/// Hand the screen to `client`. Its next update shows the whole canvas as Page
/// (also when it asks for Fast); if it makes none within 1 s, the gui shows its
/// canvas with a Page refresh itself (M2.1 spec §1).
void pos_gui_set_owner(PosGuiClient client);
PosGuiClient pos_gui_owner(void);
/// The app has ended: if it owns the screen, the desktop gets it back (as
/// pos_gui_set_owner). While the lock screen is up nothing changes.
void pos_gui_release_app(void);
/// Take the screen for `client` and show its canvas now with a Page refresh, no
/// clear (lock page, wake repaint, shutdown, M2.1 spec §1). Before the boot's
/// first present this is still clear + present from white.
esp_err_t pos_gui_show_page(PosGuiClient client);
/// Take the screen for `client`, clear the physical panel to white, then present
/// `client`'s canvas from white (shutdown final freeze frame).
esp_err_t pos_gui_show_clear_full(PosGuiClient client);
/// Middle-key long press: show the owner's canvas again with a Full refresh.
esp_err_t pos_gui_refresh_full(void);

/* ---- Desktop events (pos_services.c) ---- */

void pos_desktop_post(const PosEvent* ev);
void pos_desktop_post_sys(uint8_t type);
/// M4: free slots in the desktop's event queue (remote input waits for room).
int pos_desktop_queue_room(void);

/* ---- Status (pos_services.c) ---- */

void pos_status_set_battery(bool valid, uint8_t percent, bool charging, bool full);
void pos_status_set_card(bool present, bool mounted, bool needs_format, uint64_t capacity, uint64_t free_bytes);
bool pos_status_card_mounted(void);
/// Re-read the PMU clock (boot, wake, every 10 minutes).
void pos_status_sync_clock(void);
/// Local time (UTC+8). False when the clock was never set.
bool pos_status_local_time(uint32_t* unix_sec);
void pos_notice_set(const char* text);

/* ---- Input thread (pos_input.c), spec §6.2 ---- */

esp_err_t pos_input_start(void);

/* ---- Lock (pos_power.c), spec §6.3. Runs on the input thread. ---- */

// M3 settings service (pos_settings.c): load picoos_cfg. After pos_net_init().
void pos_settings_init(void);

void pos_power_init(void);
/// Short power-key presses are ignored until this uptime (boot / wake window).
bool pos_power_key_ignored(uint32_t now_ms);
/// M4: the lock page only (Wi-Fi and PicoLink keep running). Input thread.
void pos_power_lock(const char* why);
/// M4: back to the previous screen (power key while locked and awake). Input thread.
void pos_power_unlock(const char* why);
/// M4: sleep in PosSettingSleepTier while locked (Wi-Fi off), until a wake.
/// True: a pickup woke it and the device is locked and online again. Input thread.
bool pos_power_sleep(const char* why);
/// M4: redraw the lock page header (PC mark) with a Page refresh of that area, if locked.
void pos_power_lock_header_refresh(void);
/// Shutdown screen and power-off (M2.1 spec §2.2). Returns only if the PMU did
/// not cut power: then the card is mounted again, the previous owner is back and
/// the desktop shows a notice.
void pos_power_shutdown(PosShutdownReason reason);

/* ---- Apps (pos_apps.c), spec §6.4 ---- */

esp_err_t pos_apps_init(void);
bool pos_apps_record(int index, PosAppRecord* out);

/* ---- Loader (pos_loader.c), spec §6.5 ---- */

esp_err_t pos_loader_init(void);
/// Ask the running app to close (middle key, card removed). Starts the 3 s clock.
void pos_loader_request_exit(const char* why);
/// Ask the running app to close and wait up to `timeout_ms` for it to return.
/// Never restarts the device (shutdown, M2.1 spec §2.2). True when no app is
/// running any more; false (and "app hung <id> (<why>)" logged) on timeout.
bool pos_loader_exit_and_wait(const char* why, uint32_t timeout_ms);
/// The app region (M2.2 spec §4.2): whether an app runs, its heap share, the region size.
void pos_loader_region(bool* running, uint32_t* used, uint32_t* total);
/// Called by the input thread every loop: restarts the device when the app
/// missed its exit deadline.
void pos_loader_poll(void);
/// Queue an input event for the running app (dropped when none runs).
void pos_loader_post(const PosEvent* ev);
/// M4: free slots in the running app's event queue; the desktop's when no app runs.
int pos_loader_queue_room(void);

/* ---- M2.2: network (pos_net.c), card (pos_card.c) ---- */

/// Once at boot, after the card and the clock: NVS, schedule. Wi-Fi stays off.
void pos_net_init(void);
/// Input thread, every loop: starts the automatic time sync when it is due.
void pos_net_poll(void);
/// Cancel whatever runs (scan / connect / sync), switch Wi-Fi off, wait for that
/// at most `timeout_ms`. Before a lock, a shutdown and a restart.
void pos_net_stop(uint32_t timeout_ms);
/// Reconnect Wi-Fi in background after waking from light sleep if it was connected before lock.
void pos_net_on_wake(void);
/// Cancel a running card speed test and wait at most `timeout_ms` (before unmounting).
void pos_card_speed_stop(uint32_t timeout_ms);

/* ---- M4: PicoLink system side (pos_link_sys.h is the contract) ---- */

/// pos_power.c: a hold of this kind is active now.
bool pos_power_hold_active(PosPowerHold kind);

/// pos_link_sys.c: prompt lock and the restart timer. In start_runtime.
void pos_link_sys_init(void);
/// Input thread, every loop: prompt expiry, a due restart, the crash-counter reset.
void pos_link_sys_poll(uint32_t now_ms);
/// The system closes the prompt shown (app start, lock, shutdown): its answer is Gone.
void pos_link_prompt_system_close(const char* why);
/// Input thread: a PicoLink prompt is on screen (no idle auto-lock meanwhile).
bool pos_link_prompt_showing(void);
/// Restart from the input thread after `delay_ms` (apps closed, Wi-Fi off, card unmounted).
void pos_sys_schedule_restart(uint32_t delay_ms, const char* why);

/// pos_ota.c: an update session is open (begun, not dropped) or applying.
bool pos_ota_active(void);
/// In start_runtime after the event log: log and announce a rollback of this boot.
void pos_ota_runtime_start(void);
/// Input thread: clears the crash counter once the desktop has been up for 30 s.
void pos_ota_poll(uint32_t now_ms);

/* ---- M5: crash guard, resume, link app jobs (pos_app_ctl.c) ---- */
/// At boot after NVS init, before pos_loader_init(): loads the crash table and
/// takes (reads and erases) a resume record.
void pos_app_guard_init(void);
/// Consecutive crashes / hangs of app `id` (0..2).
uint8_t pos_app_guard_crashes(const char* id);
/// One more crash / hang of `id` (RAM; logs "app disabled <id> crashes=2" at 2).
/// True when this one disabled it.
bool pos_app_guard_bump(const char* id);
/// Set the count of `id` (0 clears it). RAM only; true if it changed.
bool pos_app_guard_set(const char* id, uint8_t crashes);
/// Write the table to NVS if it changed. Boot, desktop and input threads only.
void pos_app_guard_flush(void);
/// Before an automatic sleep closes the app: record it if the sleep is soft /
/// power-off and the app was in front (spec §5). Input thread.
void pos_app_resume_note_sleep(PosResumeWhy why, bool app_in_front);
/// Drop a resume record (power-down failed, shutdown). Input thread.
void pos_app_resume_forget(void);
/// Desktop thread, every pass of pos_desktop_next_event(): the boot resume (first
/// pass), a pending link job, the crash-table write.
void pos_app_ctl_desktop_poll(void);
/// pos_services.c: wake the desktop thread waiting for an event (a job is pending).
void pos_desktop_wake(void);

#ifdef __cplusplus
}
#endif
