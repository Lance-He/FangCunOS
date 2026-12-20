/*
 * System side of the app API: what components/pos_api forwards the pos_app_*
 * calls of a running app to. Not part of the app ABI; apps never see this file.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pos_api.h"
#include "pos_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

bool pos_svc_app_next_event(PosEvent* event, uint32_t timeout_ms);
bool pos_svc_app_exit_requested(void);
PosCanvas* pos_svc_app_canvas(void);
/// 0 on success, negative on error (pos_app_update()).
int pos_svc_app_update(PosRefresh mode, const PosRect* area);
/// Manifest id of the running app ("" when none).
const char* pos_svc_app_id(void);
/// M5: install directory name of the running app under /sdcard/PicoOS/apps ("" when none).
const char* pos_svc_app_dir(void);
/// M5: manifest "permissions" of the running app as POS_APP_PERM_* bits (0 when none
/// runs). Unknown permission names in a manifest are ignored.
uint32_t pos_svc_app_perms(void);
#define POS_APP_PERM_FILES_SHARED 0x01u   ///< "files.shared": the "shared:" root (M5 spec §3.1)
/// Roots of the app file API (M5 spec §3.1).
#define POS_APP_DATA_ROOT "/sdcard/PicoOS/data"
#define POS_APP_SHARED_ROOT "/sdcard/PicoOS/shared"
/// Local wall-clock time (UTC+8), as pos_sys_status().
bool pos_svc_app_time(uint32_t* unix_sec);

/* The app heap (manifest heap_kb), discarded as a whole when the app ends. */
void* pos_svc_app_malloc(size_t size);
void* pos_svc_app_calloc(size_t n, size_t size);
void* pos_svc_app_realloc(void* ptr, size_t size);
void pos_svc_app_free(void* ptr);

/// abort() / a failed assert() in the app: log, mark the crash, restart.
void pos_svc_app_crash(const char* what) __attribute__((noreturn));

#ifdef __cplusplus
}
#endif
