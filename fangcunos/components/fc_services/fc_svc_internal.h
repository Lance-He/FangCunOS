/*
 * fc_services internal declarations shared by the service modules.
 */
#pragma once

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "fc_api.h"
#include "fc_app_guard.h"
#include "fc_apps_scan.h"
#include "fc_input_logic.h"
#include "fc_link_sys.h"
#include "fc_services.h"
#include "fc_shutdown_page.h"
#include "fc_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Log tag of every service line (the acceptance log tag, as in M1).
#define FC_SVC_TAG "fangcunos"

#define FC_SVC_SCREEN_W 684
#define FC_SVC_SCREEN_H 1216

#define FC_SVC_APPS_DIR "/sdcard/FangCun/apps"
#define FC_SVC_SYSTEM_DIR "/sdcard/FangCun/system"

/// Owner tag of the thread that runs an app loaded from the card.
#define FC_SVC_APP_ID_EXTERNAL 1u

uint32_t fc_svc_millis(void);
void* fc_svc_psram_alloc(size_t size);
void fc_svc_psram_free(void* ptr);

/* ---- Event log (fc_eventlog.c), spec §6.7 ---- */

void fc_evlog_init(void);
/// One line: serial "M2: <text>", and "<uptime ms> <text>" appended to
/// /sdcard/FangCun/system/events.log when the card is mounted. English only.
void fc_evlog(const char* format, ...) __attribute__((format(printf, 1, 2)));

/* ---- One-time PicoOS -> FangCunOS migration (fc_migrate.c, FangCunOS 0.6.0) ---- */

/// Copies the old NVS namespaces into the new ones (only while a new one is empty).
/// Right after nvs_flash_init(), before any service opens its namespace.
void fc_migrate_nvs(void);
/// Moves /sdcard/PicoOS to /sdcard/FangCun and renames data/com.picoos.* dirs.
/// After every successful card mount. Never deletes, never overwrites, never formats.
void fc_migrate_card(void);

/* ---- gui (fc_gui.c), spec §6.1 ---- */

typedef enum {
    FcGuiDesktop = 0,
    FcGuiApp = 1,
    FcGuiSystem = 2,
    FcGuiClientCount = 3,
} FcGuiClient;

esp_err_t fc_gui_init(void);
FcCanvas* fc_gui_canvas(FcGuiClient client);
/// The app canvas is created by the loader for each run; NULL detaches it.
void fc_gui_set_app_canvas(FcCanvas* canvas);
/// Show `client`'s canvas if it owns the screen; ESP_OK without drawing otherwise.
esp_err_t fc_gui_update(FcGuiClient client, FcRefresh mode, const FcRect* area);
/// Hand the screen to `client`. Its next update shows the whole canvas as Page
/// (also when it asks for Fast); if it makes none within 1 s, the gui shows its
/// canvas with a Page refresh itself (M2.1 spec §1).
void fc_gui_set_owner(FcGuiClient client);
FcGuiClient fc_gui_owner(void);
/// The app has ended: if it owns the screen, the desktop gets it back (as
/// fc_gui_set_owner). While the lock screen is up nothing changes.
void fc_gui_release_app(void);
/// Take the screen for `client` and show its canvas now with a Page refresh, no
/// clear (lock page, wake repaint, shutdown, M2.1 spec §1). Before the boot's
/// first present this is still clear + present from white.
esp_err_t fc_gui_show_page(FcGuiClient client);
/// Take the screen for `client`, clear the physical panel to white, then present
/// `client`'s canvas from white (shutdown final freeze frame).
esp_err_t fc_gui_show_clear_full(FcGuiClient client);
/// Middle-key long press: show the owner's canvas again with a Full refresh.
esp_err_t fc_gui_refresh_full(void);

/* ---- Desktop events (fc_services.c) ---- */

void fc_desktop_post(const FcEvent* ev);
void fc_desktop_post_sys(uint8_t type);
/// M4: free slots in the desktop's event queue (remote input waits for room).
int fc_desktop_queue_room(void);

/* ---- Status (fc_services.c) ---- */

void fc_status_set_battery(bool valid, uint8_t percent, bool charging, bool full);
void fc_status_set_card(bool present, bool mounted, bool needs_format, uint64_t capacity, uint64_t free_bytes);
bool fc_status_card_mounted(void);
/// Re-read the PMU clock (boot, wake, every 10 minutes).
void fc_status_sync_clock(void);
/// Local time (UTC+8). False when the clock was never set.
bool fc_status_local_time(uint32_t* unix_sec);
void fc_notice_set(const char* text);

/* ---- Input thread (fc_input.c), spec §6.2 ---- */

esp_err_t fc_input_start(void);

/* ---- Lock (fc_power.c), spec §6.3. Runs on the input thread. ---- */

// M3 settings service (fc_settings.c): load fangcun_cfg. After fc_net_init().
void fc_settings_init(void);

void fc_power_init(void);
/// Short power-key presses are ignored until this uptime (boot / wake window).
bool fc_power_key_ignored(uint32_t now_ms);
/// M4: the lock page only (Wi-Fi and FCLink keep running). Input thread.
void fc_power_lock(const char* why);
/// M4: back to the previous screen (power key while locked and awake). Input thread.
void fc_power_unlock(const char* why);
/// M4: sleep in FcSettingSleepTier while locked (Wi-Fi off), until a wake.
/// True: a pickup woke it and the device is locked and online again. Input thread.
bool fc_power_sleep(const char* why);
/// M4: redraw the lock page header (PC mark) with a Page refresh of that area, if locked.
void fc_power_lock_header_refresh(void);
/// Shutdown screen and power-off (M2.1 spec §2.2). Returns only if the PMU did
/// not cut power: then the card is mounted again, the previous owner is back and
/// the desktop shows a notice.
void fc_power_shutdown(FcShutdownReason reason);

/* ---- Apps (fc_apps.c), spec §6.4 ---- */

esp_err_t fc_apps_init(void);
bool fc_apps_record(int index, FcAppRecord* out);

/* ---- Loader (fc_loader.c), spec §6.5 ---- */

esp_err_t fc_loader_init(void);
/// Ask the running app to close (middle key, card removed). Starts the 3 s clock.
void fc_loader_request_exit(const char* why);
/// Ask the running app to close and wait up to `timeout_ms` for it to return.
/// Never restarts the device (shutdown, M2.1 spec §2.2). True when no app is
/// running any more; false (and "app hung <id> (<why>)" logged) on timeout.
bool fc_loader_exit_and_wait(const char* why, uint32_t timeout_ms);
/// The app region (M2.2 spec §4.2): whether an app runs, its heap share, the region size.
void fc_loader_region(bool* running, uint32_t* used, uint32_t* total);
/// Called by the input thread every loop: restarts the device when the app
/// missed its exit deadline.
void fc_loader_poll(void);
/// Queue an input event for the running app (dropped when none runs).
void fc_loader_post(const FcEvent* ev);
/// M4: free slots in the running app's event queue; the desktop's when no app runs.
int fc_loader_queue_room(void);

/* ---- M2.2: network (fc_net.c), card (fc_card.c) ---- */

/// Once at boot, after the card and the clock: NVS, schedule. Wi-Fi stays off.
void fc_net_init(void);
/// Input thread, every loop: starts the automatic time sync when it is due.
void fc_net_poll(void);
/// Cancel whatever runs (scan / connect / sync), switch Wi-Fi off, wait for that
/// at most `timeout_ms`. Before a lock, a shutdown and a restart.
void fc_net_stop(uint32_t timeout_ms);
/// Reconnect Wi-Fi in background after waking from light sleep if it was connected before lock.
void fc_net_on_wake(void);
/// Cancel a running card speed test and wait at most `timeout_ms` (before unmounting).
void fc_card_speed_stop(uint32_t timeout_ms);

/* ---- M4: FCLink system side (fc_link_sys.h is the contract) ---- */

/// fc_power.c: a hold of this kind is active now.
bool fc_power_hold_active(FcPowerHold kind);

/// fc_link_sys.c: prompt lock and the restart timer. In start_runtime.
void fc_link_sys_init(void);
/// Input thread, every loop: prompt expiry, a due restart, the crash-counter reset.
void fc_link_sys_poll(uint32_t now_ms);
/// The system closes the prompt shown (app start, lock, shutdown): its answer is Gone.
void fc_link_prompt_system_close(const char* why);
/// Input thread: a FCLink prompt is on screen (no idle auto-lock meanwhile).
bool fc_link_prompt_showing(void);
/// Restart from the input thread after `delay_ms` (apps closed, Wi-Fi off, card unmounted).
void fc_sys_schedule_restart(uint32_t delay_ms, const char* why);

/// fc_ota.c: an update session is open (begun, not dropped) or applying.
bool fc_ota_active(void);
/// In start_runtime after the event log: log and announce a rollback of this boot.
void fc_ota_runtime_start(void);
/// Input thread: clears the crash counter once the desktop has been up for 30 s.
void fc_ota_poll(uint32_t now_ms);

/* ---- M5: crash guard, resume, link app jobs (fc_app_ctl.c) ---- */
/// At boot after NVS init, before fc_loader_init(): loads the crash table and
/// takes (reads and erases) a resume record.
void fc_app_guard_init(void);
/// Consecutive crashes / hangs of app `id` (0..2).
uint8_t fc_app_guard_crashes(const char* id);
/// One more crash / hang of `id` (RAM; logs "app disabled <id> crashes=2" at 2).
/// True when this one disabled it.
bool fc_app_guard_bump(const char* id);
/// Set the count of `id` (0 clears it). RAM only; true if it changed.
bool fc_app_guard_set(const char* id, uint8_t crashes);
/// Write the table to NVS if it changed. Boot, desktop and input threads only.
void fc_app_guard_flush(void);
/// Before an automatic sleep closes the app: record it if the sleep is soft /
/// power-off and the app was in front (spec §5). Input thread.
void fc_app_resume_note_sleep(FcResumeWhy why, bool app_in_front);
/// Drop a resume record (power-down failed, shutdown). Input thread.
void fc_app_resume_forget(void);
/// Desktop thread, every pass of fc_desktop_next_event(): the boot resume (first
/// pass), a pending link job, the crash-table write.
void fc_app_ctl_desktop_poll(void);
/// fc_services.c: wake the desktop thread waiting for an event (a job is pending).
void fc_desktop_wake(void);

#ifdef __cplusplus
}
#endif
