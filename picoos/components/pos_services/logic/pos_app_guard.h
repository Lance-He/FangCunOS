/*
 * Pure parts of M5 (docs/03_design/M5_实施规格.md §4, §5, §6.1). No ESP-IDF, no
 * FreeRTOS: host-tested by test_host/pos_app_guard_test.c. Locks and storage are
 * the callers' (pos_app_ctl.c).
 *
 *   crash table   consecutive crashes / hangs per app, at most 16 records,
 *                 oldest dropped; the NVS blob layout
 *   resume        when a cold-start resume is recorded; "erase first, then launch"
 *   app control   what the link's launch / stop / enable answer, given the state
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pos_link_sys.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Crash table (spec §4) ---- */

#define POS_CG_MAX 16      ///< records kept; the oldest goes when a 17th app needs one
#define POS_CG_LIMIT 2     ///< consecutive crashes / hangs that disable an app

typedef struct {
    uint32_t id_crc;       ///< CRC-32 of the manifest id
    uint8_t crashes;       ///< 1..POS_CG_LIMIT (apps at 0 have no record)
} PosCgEntry;

typedef struct {
    int count;
    PosCgEntry e[POS_CG_MAX];   ///< oldest first; a change moves a record to the end
} PosCgTable;

void pos_cg_init(PosCgTable* t);
/// CRC-32 (the zlib one) of `id`; the key of its record.
uint32_t pos_cg_id_crc(const char* id);
/// Consecutive crashes of the app with this key (0 without a record).
uint8_t pos_cg_get(const PosCgTable* t, uint32_t id_crc);
static inline bool pos_cg_disabled(uint8_t crashes) { return crashes >= POS_CG_LIMIT; }
/// One more crash / hang (capped at POS_CG_LIMIT). Returns the new count; the
/// record becomes the newest; a new record in a full table drops the oldest.
uint8_t pos_cg_bump(PosCgTable* t, uint32_t id_crc);
/// Set the count (0 drops the record). Returns true if the table changed.
bool pos_cg_set(PosCgTable* t, uint32_t id_crc, uint8_t crashes);

/// NVS blob: "CG", version 1, count, then per record the CRC (little endian) and
/// the count (5 bytes each). At most POS_CG_BLOB_MAX bytes.
#define POS_CG_BLOB_MAX (4 + 5 * POS_CG_MAX)
size_t pos_cg_encode(const PosCgTable* t, uint8_t* out, size_t size);
/// False (and an empty table) for anything that is not a valid blob.
bool pos_cg_decode(PosCgTable* t, const uint8_t* in, size_t len);

/* ---- Cold-start resume (spec §5) ---- */

typedef enum {
    PosResumeSleepSoft = 0,     ///< the automatic sleep goes to soft sleep
    PosResumeSleepOff,          ///< the automatic sleep goes to the power-off tier
    PosResumeSleepLight,        ///< light sleep: the app keeps running, nothing to resume
    PosResumeShutdownKey,       ///< the user held the power key
    PosResumeShutdownBattery,   ///< low battery
    PosResumeShutdownAutoOff,   ///< the auto power-off after a long light sleep
    PosResumeCrash,             ///< the app crashed or hung (restart)
} PosResumeWhy;

/// True only for an automatic soft / power-off-tier sleep with an app in front.
bool pos_resume_should_record(PosResumeWhy why, bool app_in_front);

typedef struct {
    /// Read the stored directory; false when there is none.
    bool (*read)(void* ctx, char* dir, size_t dir_size);
    /// Erase it; false when the erase failed.
    bool (*erase)(void* ctx);
} PosResumeStore;

/// At boot: read the record and erase it before anything else. True (and `dir`)
/// only when there was one and the erase worked, so an app that crashes at once
/// cannot restart the device over and over.
bool pos_resume_take(const PosResumeStore* store, void* ctx, char* dir, size_t dir_size);

typedef enum {
    PosResumeNone = 0,          ///< nothing to resume
    PosResumeGone,              ///< the app is not in the list any more
    PosResumeNotRunnable,       ///< not runnable by this firmware
    PosResumeDisabled,          ///< stopped by the crash guard
    PosResumeLaunched,
    PosResumeLaunchFailed,
} PosResumeResult;

/* ---- App control for the link (spec §6.1) ---- */

typedef struct {
    int index;                  ///< in the app list
    bool runnable;
    bool disabled;
    char reason[48];            ///< why not runnable ("" when runnable)
} PosAppCtlApp;

/// What the desktop-thread job uses; ctx is passed through.
typedef struct {
    /// The app installed in `dir`; false when it is not in the list.
    bool (*find)(void* ctx, const char* dir, PosAppCtlApp* out);
    /// Directory of the running app; false when none runs.
    bool (*running_dir)(void* ctx, char* out, size_t out_size);
    /// Ask the running app to close; true when it ended within `timeout_ms`
    /// (never restarts the device).
    bool (*close_app)(void* ctx, uint32_t timeout_ms);
    /// Start app `index`; false with `reason` set on failure.
    bool (*launch)(void* ctx, int index, char* reason, size_t reason_size);
    /// Clear the crash count of app `index`.
    void (*enable)(void* ctx, int index);
} PosAppCtlOps;

#define POS_APPCTL_CLOSE_MS 3000u
#define POS_APPCTL_DISABLED_REASON "连续出错 2 次，已停用"

/// Launch (spec §6.1): locked -> Locked; a firmware update in progress (`updating`)
/// -> Busy, as remote input is refused then; unknown -> NotFound; not runnable /
/// disabled -> NotRunnable with `reason`; the same app already running -> Ok;
/// another app running that does not close in 3 s -> Busy; loader failure ->
/// Failed with `reason`.
PosLinkAppResult pos_appctl_launch(const PosAppCtlOps* ops, void* ctx, bool locked, bool updating, const char* dir,
                                   char* reason, size_t reason_size);
/// Stop: locked -> Locked; updating -> Busy; nothing running -> Ok, *stopped false;
/// closed -> Ok, *stopped true; not closed in 3 s -> Busy.
PosLinkAppResult pos_appctl_stop(const PosAppCtlOps* ops, void* ctx, bool locked, bool updating, bool* stopped);
/// Enable is allowed during an update (it only clears a count).
/// Enable: unknown -> NotFound, else Ok (also when it was not disabled).
PosLinkAppResult pos_appctl_enable(const PosAppCtlOps* ops, void* ctx, const char* dir);

/// Resume at boot, once the desktop is up: the same checks as a launch, silently.
PosResumeResult pos_appctl_resume(const PosAppCtlOps* ops, void* ctx, const char* dir);

#ifdef __cplusplus
}
#endif
