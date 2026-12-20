/*
 * System side for PicoLink (M4, docs/03_design/M4_PicoLink_设计.md §4.2/§4.3).
 * Implemented in pos_services (session S2); called only by components/pos_link
 * (session S1). Not part of the app ABI. CONTRACT: change only through the
 * design owner.
 *
 * Threading: every function here may be called from any thread (the HTTP server's
 * tasks) unless stated; none blocks longer than stated.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Screen mirror ---- */

#define POS_LINK_SCREEN_W 684
#define POS_LINK_SCREEN_H 1216
/// Packed 4-bit logical image: two pixels per byte, even pixel in the low nibble,
/// rows of POS_LINK_SCREEN_W / 2 bytes (same layout as pos_hal_display_blit).
#define POS_LINK_SCREEN_BYTES (POS_LINK_SCREEN_W / 2 * POS_LINK_SCREEN_H)

/// Number of the frame now on the panel: +1 after every successful present
/// (desktop, app, lock screen, dialogs - anything). Never 0 after boot.
uint32_t pos_screen_frame_id(void);

/// Block until the frame id differs from `after` or `timeout_ms` passes. Returns
/// the current frame id either way.
uint32_t pos_screen_wait(uint32_t after, uint32_t timeout_ms);

/// Copy what is on the panel now (as last presented, logical orientation) into
/// `out` (POS_LINK_SCREEN_BYTES, any memory; PSRAM is fine). `frame_id` gets the
/// id of the copied frame, `locked` whether the lock screen is shown, `app_dir`
/// (may be NULL, size >= 65: an app id is up to 64 chars) the running app's directory or "". < 30 ms.
esp_err_t pos_screen_copy(uint8_t* out, size_t out_size, uint32_t* frame_id, bool* locked, char* app_dir,
                          size_t app_dir_size);

/* ---- Remote input ---- */

typedef enum {
    PosLinkKeyLeft = 1,
    PosLinkKeyMiddle = 2,
    PosLinkKeyRight = 3,
} PosLinkKey;

/// Feed a key press as if the physical key was pressed (short, or long = held
/// >= 0.8 s). Counts as user activity. ESP_ERR_INVALID_STATE while locked (never
/// unlocks), ESP_ERR_INVALID_ARG for a bad key.
esp_err_t pos_input_inject_key(PosLinkKey key, bool long_press);
/// Feed a tap at logical (x, y). Same rules; ESP_ERR_INVALID_ARG off-screen.
esp_err_t pos_input_inject_tap(int x, int y);

/* ---- Log ring (esp_log capture, installed at the very start of app_main) ---- */

#define POS_LOGRING_LINE_MAX 200

typedef struct {
    uint32_t seq;      ///< 1, 2, 3 ... per line
    uint32_t ms;       ///< pos_svc_millis() when captured
    char level;        ///< 'E' 'W' 'I' 'D' 'V', '?' if not parsed
    char tag[24];
    char text[POS_LOGRING_LINE_MAX];  ///< without the level/time/tag prefix, no colour codes, no newline
} PosLogLine;

/// Install the capture (idempotent). Called first thing in app_main.
void pos_logring_init(void);
/// Copy up to `max` lines with seq > after into `out`. `dropped` (may be NULL)
/// gets how many lines after `after` were already overwritten. Returns the count.
int pos_logring_read(uint32_t after, PosLogLine* out, int max, uint32_t* dropped);
/// Wait until a line with seq > after exists or timeout; returns the newest seq.
uint32_t pos_logring_wait(uint32_t after, uint32_t timeout_ms);

/* ---- Prompts on the device (desktop shows them; pos_link waits) ---- */

typedef enum {
    PosLinkPromptNone = 0,
    PosLinkPromptPair,   ///< show `host` and the 6-digit `code`; one button "取消"
    PosLinkPromptOta,    ///< "电脑请求升级到 <version>"; buttons "升级" / "取消"
} PosLinkPromptKind;

typedef enum {
    PosLinkAnswerPending = 0,
    PosLinkAnswerAccept,   ///< OTA "升级" (never for Pair: pairing finishes by code)
    PosLinkAnswerCancel,   ///< the user pressed 取消
    PosLinkAnswerGone,     ///< could not be shown / was closed by the system (app started, lock, timeout)
} PosLinkAnswer;

typedef struct {
    PosLinkPromptKind kind;
    uint32_t id;           ///< chosen by the caller (pos_link): non-zero, new per prompt
    char host[33];         ///< Pair: computer name (already filtered to printable chars)
    char code[7];          ///< Pair: "123456"
    char version[24];      ///< Ota: version text from the computer
} PosLinkPrompt;

/// Show a prompt. ESP_ERR_INVALID_STATE when the desktop is not in front (app
/// running), the device is locked, or another prompt is shown (one at a time).
/// Posts PosSysEventLink to the desktop.
esp_err_t pos_link_prompt_show(const PosLinkPrompt* prompt);
/// The answer so far for prompt `id` (Pending while shown).
PosLinkAnswer pos_link_prompt_answer(uint32_t id);
/// Close prompt `id` from the link side (pairing done, expired). No-op if not shown.
void pos_link_prompt_close(uint32_t id);

/* Desktop side (called on the desktop thread after PosSysEventLink): */
/// Copy the prompt to show now; false if none.
bool pos_link_prompt_current(PosLinkPrompt* out);
/// The desktop's answer (Accept / Cancel), or Gone when it closed it itself.
void pos_link_prompt_reply(uint32_t id, PosLinkAnswer answer);

/* ---- Keep awake ---- */

typedef enum {
    PosPowerHoldLink = 1,  ///< PC connection mode (design §4.5): no idle auto-lock, no sleep, no auto-off; a key lock still locks but never sleeps
    PosPowerHoldOta = 2,   ///< OTA in progress: also no auto-lock, no shutdown by the idle timer
} PosPowerHold;

/// Reference-counted per kind. Release must pair with hold.
void pos_power_hold(PosPowerHold kind);
void pos_power_release(PosPowerHold kind);

/// True while the lock screen is shown (or the device is going to sleep).
bool pos_power_is_locked(void);

/* ---- OTA (design §4.3). One session at a time; called from the HTTP tasks. ---- */

#define POS_OTA_MAX_BYTES (3u * 1024u * 1024u)

typedef enum {
    PosOtaOk = 0,
    PosOtaBusy,          ///< app running or another session open
    PosOtaLocked,
    PosOtaTooLarge,
    PosOtaLowBattery,    ///< < 30 % and not charging
    PosOtaNoPartition,   ///< no free ota slot (partition table not migrated)
    PosOtaBadImage,      ///< esp_ota_end failed or project_name is not "picoos"
    PosOtaBadHash,
    PosOtaIo,            ///< flash write failed
} PosOtaResult;

/// Check the preconditions (no prompt yet), erase nothing. The confirmation prompt
/// is pos_link's job (pos_link_prompt_show with PosLinkPromptOta).
PosOtaResult pos_ota_check(uint32_t size);
/// After the user accepted: open the next slot (esp_ota_begin with the size),
/// hold PosPowerHoldOta, show the progress page. `sha256` is the expected digest.
PosOtaResult pos_ota_begin(uint32_t size, const uint8_t sha256[32], const char* version);
/// Append the next bytes (any chunk size). Updates the progress page every 10 %.
PosOtaResult pos_ota_write(const void* data, size_t len);
/// All bytes written: verify hash, esp_ota_end, project name, set the boot
/// partition. On any failure the session is aborted.
PosOtaResult pos_ota_finish(void);
/// Drop the session (before or after finish, before apply). Releases the hold.
void pos_ota_abort(void);
/// Show "正在重启", restart after `delay_ms`. Only after a successful finish.
esp_err_t pos_ota_apply(uint32_t delay_ms);

/// "factory", "ota_0" or "ota_1": the partition running now.
const char* pos_ota_running_label(void);
/// Number of OTA app slots in the partition table (0 before the migration).
int pos_ota_slot_count(void);
/// True if this boot is the factory fallback after a crash loop (design §4.3 step 5).
bool pos_ota_rolled_back(void);

/* ---- Misc ---- */

/// Apps root on the card (same as the scan uses) and the link's work directories.
#define POS_LINK_APPS_DIR "/sdcard/PicoOS/apps"
#define POS_LINK_STAGING_DIR "/sdcard/PicoOS/apps/.staging"
#define POS_LINK_TRASH_DIR "/sdcard/PicoOS/apps/.trash"
/// The app scan skips every directory whose name starts with '.'.

/// Directory name of the running app, or false when none runs.
bool pos_loader_running_dir(char* out, size_t out_size);

/* M5 (spec §6.1): app control for the link. Each call hands the work to the desktop
 * thread and waits for the outcome, so call them from the link's worker only. */

typedef enum {
    PosLinkAppOk = 0,
    PosLinkAppNotFound,      ///< no such directory in the app list
    PosLinkAppLocked,        ///< the device is locked (as remote input)
    PosLinkAppBusy,          ///< the running app did not end within 3 s, or the desktop did not answer
    PosLinkAppNotRunnable,   ///< not runnable by this firmware, or disabled; `reason` is set
    PosLinkAppFailed,        ///< the loader refused it; `reason` is set
} PosLinkAppResult;

/// Start app `dir`. If another app runs it is asked to close first. Returns once the
/// app is running, or with the failure. `reason` (may be NULL) gets a user-facing
/// Chinese message for NotRunnable / Failed. Blocks for at most 8 s.
PosLinkAppResult pos_link_app_launch(const char* dir, char* reason, size_t reason_size);
/// Ask the running app to close and wait for it (at most 3 s; never restarts the
/// device). `*stopped` (may be NULL) is false when no app was running.
PosLinkAppResult pos_link_app_stop(bool* stopped);
/// Clear the crash count of `dir` and enable it again (M5 spec §4).
PosLinkAppResult pos_link_app_enable(const char* dir);

typedef struct {
    bool disabled;           ///< stopped by the crash guard
    uint8_t crashes;         ///< consecutive crashes / hangs
    bool has_data;           ///< /sdcard/PicoOS/data/<id> exists
} PosLinkAppState;
/// State of `dir` for GET /apps. False if it is not in the app list.
bool pos_link_app_state(const char* dir, PosLinkAppState* out);
/// Delete the data directory of the app that was installed in `dir`
/// (/sdcard/PicoOS/data/<id>, recursively). Call before the app's directory is
/// removed, so the id can still be read from its manifest. ESP_OK when there was
/// nothing to delete. ESP_ERR_INVALID_STATE while that app runs.
esp_err_t pos_link_app_remove_data(const char* dir);
/// Tell the crash guard that `dir` was installed again (commit) or removed, so its
/// crash count is cleared / its record dropped (M5 spec §4).
void pos_link_app_changed(const char* dir, bool removed);

/// Restart after `delay_ms` (shows nothing). ESP_ERR_INVALID_STATE during OTA.
esp_err_t pos_sys_reboot(uint32_t delay_ms);

/// Path of the event log (and the rotated one) on the card, for /logs/events.
const char* pos_evlog_path(bool old);

/// The manifest check used by the app scan (M2 rules) for a directory under
/// `apps_root`: true if it is a valid manifest; `reason` gets the user-facing
/// Chinese reason otherwise. `runnable` (may be NULL) says whether this firmware
/// can run it.
bool pos_apps_validate_dir(const char* apps_root, const char* dir, bool* runnable, char* reason,
                           size_t reason_size);

#ifdef __cplusplus
}
#endif
