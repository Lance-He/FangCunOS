/*
 * System side for FCLink (M4, docs/03_design/M4_FCLink_设计.md §4.2/§4.3).
 * Implemented in fc_services (session S2); called only by components/fc_link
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

#define FC_LINK_SCREEN_W 684
#define FC_LINK_SCREEN_H 1216
/// Packed 4-bit logical image: two pixels per byte, even pixel in the low nibble,
/// rows of FC_LINK_SCREEN_W / 2 bytes (same layout as fc_hal_display_blit).
#define FC_LINK_SCREEN_BYTES (FC_LINK_SCREEN_W / 2 * FC_LINK_SCREEN_H)

/// Number of the frame now on the panel: +1 after every successful present
/// (desktop, app, lock screen, dialogs - anything). Never 0 after boot.
uint32_t fc_screen_frame_id(void);

/// Block until the frame id differs from `after` or `timeout_ms` passes. Returns
/// the current frame id either way.
uint32_t fc_screen_wait(uint32_t after, uint32_t timeout_ms);

/// Copy what is on the panel now (as last presented, logical orientation) into
/// `out` (FC_LINK_SCREEN_BYTES, any memory; PSRAM is fine). `frame_id` gets the
/// id of the copied frame, `locked` whether the lock screen is shown, `app_dir`
/// (may be NULL, size >= 65: an app id is up to 64 chars) the running app's directory or "". < 30 ms.
esp_err_t fc_screen_copy(uint8_t* out, size_t out_size, uint32_t* frame_id, bool* locked, char* app_dir,
                          size_t app_dir_size);

/* ---- Remote input ---- */

typedef enum {
    FcLinkKeyLeft = 1,
    FcLinkKeyMiddle = 2,
    FcLinkKeyRight = 3,
} FcLinkKey;

/// Feed a key press as if the physical key was pressed (short, or long = held
/// >= 0.8 s). Counts as user activity. ESP_ERR_INVALID_STATE while locked (never
/// unlocks), ESP_ERR_INVALID_ARG for a bad key.
esp_err_t fc_input_inject_key(FcLinkKey key, bool long_press);
/// Feed a tap at logical (x, y). Same rules; ESP_ERR_INVALID_ARG off-screen.
esp_err_t fc_input_inject_tap(int x, int y);

/* ---- Log ring (esp_log capture, installed at the very start of app_main) ---- */

#define FC_LOGRING_LINE_MAX 200

typedef struct {
    uint32_t seq;      ///< 1, 2, 3 ... per line
    uint32_t ms;       ///< fc_svc_millis() when captured
    char level;        ///< 'E' 'W' 'I' 'D' 'V', '?' if not parsed
    char tag[24];
    char text[FC_LOGRING_LINE_MAX];  ///< without the level/time/tag prefix, no colour codes, no newline
} FcLogLine;

/// Install the capture (idempotent). Called first thing in app_main.
void fc_logring_init(void);
/// Copy up to `max` lines with seq > after into `out`. `dropped` (may be NULL)
/// gets how many lines after `after` were already overwritten. Returns the count.
int fc_logring_read(uint32_t after, FcLogLine* out, int max, uint32_t* dropped);
/// Wait until a line with seq > after exists or timeout; returns the newest seq.
uint32_t fc_logring_wait(uint32_t after, uint32_t timeout_ms);

/* ---- Prompts on the device (desktop shows them; fc_link waits) ---- */

typedef enum {
    FcLinkPromptNone = 0,
    FcLinkPromptPair,   ///< show `host` and the 6-digit `code`; one button "取消"
    FcLinkPromptOta,    ///< "电脑请求升级到 <version>"; buttons "升级" / "取消"
} FcLinkPromptKind;

typedef enum {
    FcLinkAnswerPending = 0,
    FcLinkAnswerAccept,   ///< OTA "升级" (never for Pair: pairing finishes by code)
    FcLinkAnswerCancel,   ///< the user pressed 取消
    FcLinkAnswerGone,     ///< could not be shown / was closed by the system (app started, lock, timeout)
} FcLinkAnswer;

typedef struct {
    FcLinkPromptKind kind;
    uint32_t id;           ///< chosen by the caller (fc_link): non-zero, new per prompt
    char host[33];         ///< Pair: computer name (already filtered to printable chars)
    char code[7];          ///< Pair: "123456"
    char version[24];      ///< Ota: version text from the computer
} FcLinkPrompt;

/// Show a prompt. ESP_ERR_INVALID_STATE when the desktop is not in front (app
/// running), the device is locked, or another prompt is shown (one at a time).
/// Posts FcSysEventLink to the desktop.
esp_err_t fc_link_prompt_show(const FcLinkPrompt* prompt);
/// The answer so far for prompt `id` (Pending while shown).
FcLinkAnswer fc_link_prompt_answer(uint32_t id);
/// Close prompt `id` from the link side (pairing done, expired). No-op if not shown.
void fc_link_prompt_close(uint32_t id);

/* Desktop side (called on the desktop thread after FcSysEventLink): */
/// Copy the prompt to show now; false if none.
bool fc_link_prompt_current(FcLinkPrompt* out);
/// The desktop's answer (Accept / Cancel), or Gone when it closed it itself.
void fc_link_prompt_reply(uint32_t id, FcLinkAnswer answer);

/* ---- Keep awake ---- */

typedef enum {
    FcPowerHoldLink = 1,  ///< PC connection mode (design §4.5): no idle auto-lock, no sleep, no auto-off; a key lock still locks but never sleeps
    FcPowerHoldOta = 2,   ///< OTA in progress: also no auto-lock, no shutdown by the idle timer
} FcPowerHold;

/// Reference-counted per kind. Release must pair with hold.
void fc_power_hold(FcPowerHold kind);
void fc_power_release(FcPowerHold kind);

/// True while the lock screen is shown (or the device is going to sleep).
bool fc_power_is_locked(void);

/* ---- OTA (design §4.3). One session at a time; called from the HTTP tasks. ---- */

#define FC_OTA_MAX_BYTES (3u * 1024u * 1024u)

typedef enum {
    FcOtaOk = 0,
    FcOtaBusy,          ///< app running or another session open
    FcOtaLocked,
    FcOtaTooLarge,
    FcOtaLowBattery,    ///< < 30 % and not charging
    FcOtaNoPartition,   ///< no free ota slot (partition table not migrated)
    FcOtaBadImage,      ///< esp_ota_end failed or project_name is not "fangcunos"
    FcOtaBadHash,
    FcOtaIo,            ///< flash write failed
} FcOtaResult;

/// Check the preconditions (no prompt yet), erase nothing. The confirmation prompt
/// is fc_link's job (fc_link_prompt_show with FcLinkPromptOta).
FcOtaResult fc_ota_check(uint32_t size);
/// After the user accepted: open the next slot (esp_ota_begin with the size),
/// hold FcPowerHoldOta, show the progress page. `sha256` is the expected digest.
FcOtaResult fc_ota_begin(uint32_t size, const uint8_t sha256[32], const char* version);
/// Append the next bytes (any chunk size). Updates the progress page every 10 %.
FcOtaResult fc_ota_write(const void* data, size_t len);
/// All bytes written: verify hash, esp_ota_end, project name, set the boot
/// partition. On any failure the session is aborted.
FcOtaResult fc_ota_finish(void);
/// Drop the session (before or after finish, before apply). Releases the hold.
void fc_ota_abort(void);
/// Show "正在重启", restart after `delay_ms`. Only after a successful finish.
esp_err_t fc_ota_apply(uint32_t delay_ms);

/// "factory", "ota_0" or "ota_1": the partition running now.
const char* fc_ota_running_label(void);
/// Number of OTA app slots in the partition table (0 before the migration).
int fc_ota_slot_count(void);
/// True if this boot is the factory fallback after a crash loop (design §4.3 step 5).
bool fc_ota_rolled_back(void);

/* ---- Misc ---- */

/// Apps root on the card (same as the scan uses) and the link's work directories.
#define FC_LINK_APPS_DIR "/sdcard/FangCun/apps"
#define FC_LINK_STAGING_DIR "/sdcard/FangCun/apps/.staging"
#define FC_LINK_TRASH_DIR "/sdcard/FangCun/apps/.trash"
/// The app scan skips every directory whose name starts with '.'.

/// Directory name of the running app, or false when none runs.
bool fc_loader_running_dir(char* out, size_t out_size);

/* M5 (spec §6.1): app control for the link. Each call hands the work to the desktop
 * thread and waits for the outcome, so call them from the link's worker only. */

typedef enum {
    FcLinkAppOk = 0,
    FcLinkAppNotFound,      ///< no such directory in the app list
    FcLinkAppLocked,        ///< the device is locked (as remote input)
    FcLinkAppBusy,          ///< the running app did not end within 3 s, or the desktop did not answer
    FcLinkAppNotRunnable,   ///< not runnable by this firmware, or disabled; `reason` is set
    FcLinkAppFailed,        ///< the loader refused it; `reason` is set
} FcLinkAppResult;

/// Start app `dir`. If another app runs it is asked to close first. Returns once the
/// app is running, or with the failure. `reason` (may be NULL) gets a user-facing
/// Chinese message for NotRunnable / Failed. Blocks for at most 8 s.
FcLinkAppResult fc_link_app_launch(const char* dir, char* reason, size_t reason_size);
/// Ask the running app to close and wait for it (at most 3 s; never restarts the
/// device). `*stopped` (may be NULL) is false when no app was running.
FcLinkAppResult fc_link_app_stop(bool* stopped);
/// Clear the crash count of `dir` and enable it again (M5 spec §4).
FcLinkAppResult fc_link_app_enable(const char* dir);

typedef struct {
    bool disabled;           ///< stopped by the crash guard
    uint8_t crashes;         ///< consecutive crashes / hangs
    bool has_data;           ///< /sdcard/FangCun/data/<id> exists
} FcLinkAppState;
/// State of `dir` for GET /apps. False if it is not in the app list.
bool fc_link_app_state(const char* dir, FcLinkAppState* out);
/// Delete the data directory of the app that was installed in `dir`
/// (/sdcard/FangCun/data/<id>, recursively). Call before the app's directory is
/// removed, so the id can still be read from its manifest. ESP_OK when there was
/// nothing to delete. ESP_ERR_INVALID_STATE while that app runs.
esp_err_t fc_link_app_remove_data(const char* dir);
/// Tell the crash guard that `dir` was installed again (commit) or removed, so its
/// crash count is cleared / its record dropped (M5 spec §4).
void fc_link_app_changed(const char* dir, bool removed);

/// Restart after `delay_ms` (shows nothing). ESP_ERR_INVALID_STATE during OTA.
esp_err_t fc_sys_reboot(uint32_t delay_ms);

/// Path of the event log (and the rotated one) on the card, for /logs/events.
const char* fc_evlog_path(bool old);

/// The manifest check used by the app scan (M2 rules) for a directory under
/// `apps_root`: true if it is a valid manifest; `reason` gets the user-facing
/// Chinese reason otherwise. `runnable` (may be NULL) says whether this firmware
/// can run it.
bool fc_apps_validate_dir(const char* apps_root, const char* dir, bool* runnable, char* reason,
                           size_t reason_size);

#ifdef __cplusplus
}
#endif
