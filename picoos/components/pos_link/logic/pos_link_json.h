/*
 * pos_link_json: response bodies (protocol §1, §2, §3). A small growing JSON
 * writer; strings are escaped and made valid UTF-8 (bad bytes become U+FFFD,
 * so a log line cut in the middle of a character still parses on the computer).
 * The memory comes from a caller-supplied realloc (PSRAM on the device).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void* (*PosLinkRealloc)(void* old, size_t size);

typedef struct {
    char* p;
    size_t len;
    size_t cap;
    bool oom;
    bool comma;
    bool after_key;
    PosLinkRealloc grow;
} PosLinkJson;

void pos_link_json_init(PosLinkJson* j, PosLinkRealloc grow);
/// Frees the buffer through grow(p, 0).
void pos_link_json_free(PosLinkJson* j);
/// The text (NUL-terminated), or NULL after an allocation failure.
const char* pos_link_json_text(const PosLinkJson* j);

void pos_link_json_obj_begin(PosLinkJson* j);
void pos_link_json_obj_end(PosLinkJson* j);
void pos_link_json_arr_begin(PosLinkJson* j);
void pos_link_json_arr_end(PosLinkJson* j);
void pos_link_json_key(PosLinkJson* j, const char* key);
/// NULL writes null.
void pos_link_json_str(PosLinkJson* j, const char* s);
void pos_link_json_strn(PosLinkJson* j, const char* s, size_t n);
void pos_link_json_u64(PosLinkJson* j, uint64_t v);
void pos_link_json_i64(PosLinkJson* j, int64_t v);
void pos_link_json_bool(PosLinkJson* j, bool v);
void pos_link_json_null(PosLinkJson* j);

/* ---- errors (protocol §1) ---- */

typedef enum {
    PosLinkErrBadRequest = 0,
    PosLinkErrUnauthorized,
    PosLinkErrDeclined,
    PosLinkErrNotFound,
    PosLinkErrBusy,
    PosLinkErrLocked,
    PosLinkErrExpired,
    PosLinkErrTooLarge,
    PosLinkErrInvalid,
    PosLinkErrRateLimited,
    PosLinkErrInternal,
    PosLinkErrNoCard,
    PosLinkErrCount
} PosLinkErr;

int pos_link_err_status(PosLinkErr e);
/// "bad_request", "unauthorized", ...
const char* pos_link_err_code(PosLinkErr e);
/// Default user-facing Chinese message.
const char* pos_link_err_text(PosLinkErr e);
/// {"ok": false, "error": ..., "message": ...}; `message` NULL picks the default.
void pos_link_json_error(PosLinkJson* j, PosLinkErr e, const char* message);
/// {"ok": true}
void pos_link_json_ok(PosLinkJson* j);

/* ---- /hello and discovery ---- */

typedef struct {
    const char* os_version;
    const char* build;      ///< 8 hex digits
    const char* device_id;  ///< 12 hex digits
    const char* name;       ///< "Pico-E5F6"
    const char* model;
    uint16_t port;
} PosLinkHello;

/// `with_ok` false for the UDP reply.
void pos_link_json_hello(PosLinkJson* j, const PosLinkHello* h, bool with_ok, bool paired);
/// device_id and name from the STA MAC.
void pos_link_device_ids(const uint8_t mac[6], char device_id[13], char name[10]);

/* ---- /info ---- */

typedef struct {
    const char* os_version;
    const char* build;
    const char* api;
    const char* idf;
    const char* partition;  ///< NULL -> null
    int ota_slots;
    uint32_t uptime_s;
    const char* reset_reason;
    bool rolled_back;
    uint32_t internal_free, internal_min, psram_free, psram_min;
    bool battery_valid;
    uint8_t battery_percent;
    bool charging, charge_full;
    bool card_present, card_mounted;
    bool card_detail;       ///< total / free / apps_bytes known
    uint64_t card_total, card_free, apps_bytes;
    const char* ssid;       ///< NULL -> null
    bool rssi_valid;
    int rssi;
    const char* ip;         ///< NULL -> null
    bool time_valid;
    uint32_t local_unix;
    uint16_t screen_w, screen_h;
    bool locked;
    const char* app;        ///< NULL -> null
    uint32_t set_sound, set_key_click, set_lock_sec, set_link;
} PosLinkInfo;

void pos_link_json_info(PosLinkJson* j, const PosLinkInfo* in);

/// esp_reset_reason_t value -> "poweron", "panic", ... ("unknown" for others).
const char* pos_link_reset_reason_name(int reason);

/* ---- /logs ---- */

typedef struct {
    uint32_t seq;
    uint32_t ms;
    char level;
    const char* tag;
    const char* text;
} PosLinkLogView;

/// One {"seq": .., "ms": .., "level": "I", "tag": .., "text": ..}; level not in
/// E W I D V becomes "?".
void pos_link_json_log_line(PosLinkJson* j, const PosLinkLogView* line);
void pos_link_json_logs(PosLinkJson* j, const PosLinkLogView* lines, int count, uint32_t next, uint32_t dropped);

/* ---- /apps ---- */

typedef struct {
    const char* dir;
    const char* id;
    const char* name;
    const char* version;
    bool runnable;
    const char* reason;
    bool has_icon;
    uint64_t bytes;
    bool disabled;     ///< M5: stopped by the crash guard
    uint8_t crashes;   ///< M5: consecutive crashes / hangs
    bool has_data;     ///< M5: /sdcard/PicoOS/data/<id> exists
} PosLinkAppView;

void pos_link_json_apps_begin(PosLinkJson* j, const char* running);
void pos_link_json_app(PosLinkJson* j, const PosLinkAppView* a);
void pos_link_json_apps_end(PosLinkJson* j);

/* ---- M5 app control (protocol §3.6.1) ----
 * `result` is a PosLinkAppResult (pos_link_sys.h): 0 Ok, 1 NotFound, 2 Locked,
 * 3 Busy, 4 NotRunnable, 5 Failed (pos_link_apps.c checks the values). */

/// True for Ok; otherwise `err` gets the error to answer with: NotFound -> 404,
/// Locked -> 409 locked, Busy -> 409 busy, NotRunnable / Failed -> 422 (the reason
/// goes into the message), anything else -> 500.
bool pos_link_app_result(int result, PosLinkErr* err);

#ifdef __cplusplus
}
#endif
