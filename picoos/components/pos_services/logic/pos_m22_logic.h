/*
 * Pure logic of the M2.2 services (docs/03_design/M2_2_实施规格.md): system info
 * helpers, card speed math, Wi-Fi scan merge, signal strength, connect failure
 * mapping and the automatic time-sync schedule. Host-tested.
 *
 * Numeric codes that come from ESP-IDF (reset reasons, Wi-Fi disconnect reasons,
 * FatFs volume types) are restated here so the host build needs no IDF headers;
 * the device code checks them with _Static_assert against the real enums.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pos_services.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- System information ---- */

// esp_reset_reason_t values (esp_system.h, IDF v6.1).
enum {
    POS_RST_UNKNOWN = 0,
    POS_RST_POWERON = 1,
    POS_RST_EXT = 2,
    POS_RST_SW = 3,
    POS_RST_PANIC = 4,
    POS_RST_INT_WDT = 5,
    POS_RST_TASK_WDT = 6,
    POS_RST_WDT = 7,
    POS_RST_DEEPSLEEP = 8,
    POS_RST_BROWNOUT = 9,
    POS_RST_SDIO = 10,
    POS_RST_USB = 11,
    POS_RST_JTAG = 12,
};

/// Spec §4.2 "本次启动": 上电 / 软件重启 / 崩溃后重启 / 看门狗 / 烧录后复位 / 唤醒 /
/// 其它（<数字>）. Always NUL-terminated; returns `buf`.
const char* pos_reset_reason_text(int reason, char* buf, size_t size);

/// Load of one core in percent from the idle task's run-time delta and the wall
/// delta (same clock). 0..100; 0 when wall_delta is 0.
uint8_t pos_cpu_load_pct(uint64_t idle_delta, uint64_t wall_delta);

/// "Dec 15 2026 20:30" from the compiler's __DATE__ ("Dec 15 2026", day may be
/// space-padded) and __TIME__ ("20:30:12"). Returns `buf`.
const char* pos_build_text(const char* date, const char* time, char* buf, size_t size);

typedef struct {
    bool display_ok, touch_ok, pmu_ok, imu_ok, guard_ok, guard_sealed;
    uint8_t i2c_online, i2c_total;
} PosHealthInputs;

/// The "系统" tile: everything up, the gate passed and sealed, every I2C chip answered.
bool pos_sys_healthy_eval(const PosHealthInputs* in);

/// Length of an ESP app image whose header and segments end at `after_segments`:
/// the checksum byte goes in the last byte of a 16-byte block, then the SHA-256
/// digest (32 bytes) if the header says one is appended.
uint32_t pos_app_image_len(uint32_t after_segments, bool hash_appended);

/* ---- TF card ---- */

// FatFs fs_type values (ff.h): FS_FAT12 1, FS_FAT16 2, FS_FAT32 3, FS_EXFAT 4.
/// 12 / 16 / 32, or 0 for anything else.
uint8_t pos_fat_bits(int fatfs_type);

/// KiB/s for `bytes` moved in `us` microseconds; 0 when us is 0. Saturates at UINT32_MAX.
uint32_t pos_speed_kib_s(uint64_t bytes, uint64_t us);

/// Test pattern of the speed test: byte at file offset `off`. Not constant, not
/// periodic within a sector, so a misplaced sector is caught on read-back.
uint8_t pos_speed_pattern(uint32_t off);
void pos_speed_fill(uint8_t* buf, size_t len, uint32_t off);
/// True when `buf` holds the pattern for [off, off + len).
bool pos_speed_check(const uint8_t* buf, size_t len, uint32_t off);

/* ---- Wi-Fi ---- */

typedef struct {
    uint8_t ssid[33];   ///< raw bytes from the scan record, NUL-terminated
    int8_t rssi;
    bool secured;
} PosNetRawAp;

/// Spec §5.1: drop hidden networks (empty name), merge equal names (keep the
/// strongest; "secured" from that strongest one), sort strongest first (then by
/// name), keep at most `max` (<= POS_NET_SCAN_MAX). Returns the count.
int pos_net_merge_scan(const PosNetRawAp* raw, int n, PosNetAp* out, int max);

typedef enum {
    PosNetSignalStrong = 0,   ///< >= -60 dBm
    PosNetSignalMedium = 1,   ///< >= -75 dBm
    PosNetSignalWeak = 2,
} PosNetSignal;

PosNetSignal pos_net_signal(int rssi);
/// Bars lit out of 4 for the signal icon: strong 4, medium 3 (>= -67) or 2, weak 1.
int pos_net_signal_bars(int rssi);

// wifi_err_reason_t values (esp_wifi_types_generic.h, IDF v6.1).
enum {
    POS_WIFI_REASON_AUTH_EXPIRE = 2,
    POS_WIFI_REASON_MIC_FAILURE = 14,
    POS_WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT = 15,
    POS_WIFI_REASON_NO_AP_FOUND = 201,
    POS_WIFI_REASON_AUTH_FAIL = 202,
    POS_WIFI_REASON_ASSOC_FAIL = 203,
    POS_WIFI_REASON_HANDSHAKE_TIMEOUT = 204,
    POS_WIFI_REASON_CONNECTION_FAIL = 205,
    POS_WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY = 210,
    POS_WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD = 211,
    POS_WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD = 212,
};

/// Result of a connect attempt that did not get an address in time.
/// `disconnect_reason` is the last STA_DISCONNECTED reason (0: none seen);
/// `associated` is true when the station was connected to the AP at some point.
PosNetResult pos_net_connect_failure(int disconnect_reason, bool associated);

/* ---- Automatic time sync schedule (spec §5.1) ---- */

#define POS_NET_SYNC_FIRST_MS (30u * 1000u)               ///< after boot
#define POS_NET_SYNC_PERIOD_MS (6u * 3600u * 1000u)        ///< after a good sync
#define POS_NET_SYNC_RETRY_MS (10u * 60u * 1000u)          ///< failed while the time is not valid
#define POS_NET_SYNC_CANCEL_RETRY_MS (60u * 1000u)         ///< cancelled by a lock / shutdown

typedef struct {
    uint32_t due_ms;    ///< uptime of the next automatic sync
} PosNetSched;

void pos_net_sched_init(PosNetSched* s, uint32_t now_ms);
/// True when an automatic sync should start now (a network is saved and nothing runs).
bool pos_net_sched_due(const PosNetSched* s, uint32_t now_ms, bool configured, bool busy);
/// After any sync attempt (automatic or not): next due time.
/// ok: +6 h. Cancelled: +1 min. Failed: +10 min while the clock is not valid, else +6 h.
void pos_net_sched_done(PosNetSched* s, uint32_t now_ms, PosNetResult result, bool time_valid);
/// M3 §2.3: a connect (automatic or manual) just succeeded: the next sync is due now.
void pos_net_sched_connected(PosNetSched* s, uint32_t now_ms);
/// M3 §2.3: an automatic sync should start now. Only with ntp_auto on, over a live
/// connection, while nothing else runs, once the schedule is due.
bool pos_net_auto_sync_due(const PosNetSched* s, uint32_t now_ms, bool ntp_auto, bool connected, bool busy);
/// M3 §2.3: boot auto-connect and the reconnect after waking run only with wifi_auto on,
/// a usable saved network, no live connection and no explicit user disconnect.
/// A manual connect does not ask this.
bool pos_net_auto_connect_ok(bool wifi_auto, bool available, bool configured, bool connected,
                             bool user_disconnected);

/* ---- M3.5 saved networks and auto-connect (M3 spec §5) ---- */

/// Recency order of the saved networks: NVS slots (keys s<k> / p<k>), most recently
/// connected first. Stored in NVS as the digits ("203"), "-" when empty.
typedef struct {
    uint8_t n;
    uint8_t slot[POS_NET_SAVED_MAX];
} PosNetOrder;

/// Parse the stored text. Non-digits, slots >= POS_NET_SAVED_MAX and repeats are dropped.
void pos_net_order_parse(const char* text, PosNetOrder* o);
/// "203", or "-" for an empty list. `size` >= POS_NET_SAVED_MAX + 1.
void pos_net_order_format(const PosNetOrder* o, char* out, size_t size);
/// Make `slot` the most recent (added in front when absent).
void pos_net_order_touch(PosNetOrder* o, int slot);
void pos_net_order_remove(PosNetOrder* o, int slot);
/// Slot for a network that is not saved yet: the lowest free slot, else the least
/// recently used one (it is evicted).
int pos_net_order_slot_for_new(const PosNetOrder* o);

#define POS_NET_AUTO_NETS_PER_ROUND 2
/// Saved networks in a scan (strongest first, PosNetAp.saved set): up to `max`
/// indexes into `aps`, strongest first. Returns the count.
int pos_net_auto_pick(const PosNetAp* aps, int n, int max, int* out);
/// Number of saved networks in a scan.
int pos_net_auto_saved_count(const PosNetAp* aps, int n);

/* Auto-connect cadence: one round at once after boot, wake and link drop; then
 * every 60 s for the first 10 min; then every 5 min; stopped once connected. */
#define POS_NET_AUTO_FAST_MS (60u * 1000u)
#define POS_NET_AUTO_FAST_SPAN_MS (10u * 60u * 1000u)
#define POS_NET_AUTO_SLOW_MS (5u * 60u * 1000u)

typedef struct {
    bool active;
    uint32_t start_ms;   ///< when the series began (boot / wake / drop)
    uint32_t due_ms;     ///< next round
} PosNetAuto;

/// Start a new series: the first round is due `delay_ms` from now.
void pos_net_auto_kick(PosNetAuto* a, uint32_t now_ms, uint32_t delay_ms);
void pos_net_auto_stop(PosNetAuto* a);
bool pos_net_auto_due(const PosNetAuto* a, uint32_t now_ms);
/// A round started (or was skipped) at `now_ms`: schedule the next one.
void pos_net_auto_round_done(PosNetAuto* a, uint32_t now_ms);

/* ---- Lock screen timeout ---- */

#define POS_LOCK_TIMEOUT_DEFAULT_SEC 300u

/// True iff `seconds` is one of {0, 30, 60, 180, 300, 600}.
bool pos_lock_timeout_valid(uint32_t seconds);

#ifdef __cplusplus
}
#endif
