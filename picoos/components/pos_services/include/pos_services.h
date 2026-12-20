/*
 * pos_services: what the desktop, the boot screen and main/ use (M2 spec §6).
 *
 * Contract header, written by the acceptance side. Not part of the app ABI.
 *
 * Services (all in this component): gui (screen ownership and presents), input
 * (touch, keys, power key, card polling), power (lock and wake), apps (scan of
 * /sdcard/PicoOS/apps), loader (run one app from the card), event log.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "pos_api.h"
#include "pos_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Start-up, called by main/ in this order ---- */

/// Font, canvases, gui. After pos_hal_board_init(). The desktop canvas exists from
/// here on and the boot screen is drawn on it.
esp_err_t pos_services_init_display(void);
/// Waits up to 3 s for the card probe and mounts the card if one is present.
/// ESP_OK also when there is no card.
esp_err_t pos_services_start_storage(void);
/// Input thread, power handling, loader, event log. Writes "boot ..." to the log.
esp_err_t pos_services_start_runtime(void);

/* ---- gui: the desktop's screen ---- */

/// The desktop's full-screen canvas.
PosCanvas* pos_gui_desktop_canvas(void);
/// Show the desktop canvas. Same rules as pos_app_update(), including "first update
/// after (re)gaining the screen is Page" (M2.1) and "the very first update of the
/// boot is a clear plus a full refresh from white". ESP_OK without drawing while the
/// desktop does not own the screen.
/// Unlike apps, the desktop may pass `area` with PosRefreshPage: only that area is
/// refreshed (GL16), the rest of the panel is left as it is (2026-12-16).
esp_err_t pos_gui_desktop_update(PosRefresh mode, const PosRect* area);

/* ---- Events for the desktop ----
 *
 * Same PosEvent structure as apps. The desktop receives touch and left / right key
 * events while it owns the screen, plus the system events below (types >= 0x80,
 * never delivered to apps).
 */
typedef enum {
    PosSysEventHome = 0x80,          ///< middle key (short or long) while the desktop is in front: straight to the home page
    /* The left key reaches the desktop as PosEventBack (one step back, M2.3); the
     * right key as PosEventKeyShort / KeyLong with PosKeyRight, which the desktop ignores. */
    PosSysEventResume = 0x81,        ///< woke from a lock; the canvas was repainted as it was
    PosSysEventMinute = 0x82,        ///< wall-clock minute changed (or 60 s passed if the clock is not set)
    PosSysEventStatus = 0x83,        ///< battery / charge / card state changed: re-read pos_sys_status()
    PosSysEventAppsChanged = 0x84,   ///< the app list was rescanned (card inserted / removed)
    PosSysEventAppExited = 0x85,     ///< the running app has ended; the desktop owns the screen again
    PosSysEventNotice = 0x86,        ///< a notice is waiting: pos_sys_take_notice()
    PosSysEventNet = 0x87,           ///< network state changed (scan done, connect / sync result): pos_net_status()
    PosSysEventCardTest = 0x88,      ///< the card speed test finished: pos_card_speed_result()
    PosSysEventSettings = 0x89,      ///< M3: a setting changed: re-read pos_setting_get()
    PosSysEventLink = 0x8A,          ///< M4: a PicoLink prompt opened or closed: pos_link_prompt_current() (include_sys/pos_link_sys.h)
} PosSysEventType;

bool pos_desktop_next_event(PosEvent* event, uint32_t timeout_ms);

/* ---- Status ---- */

typedef struct {
    bool battery_valid;
    uint8_t battery_percent;          ///< 0..100
    bool charging;
    bool charge_full;
    bool card_present;
    bool card_mounted;
    bool card_needs_format;           ///< present but not FAT32 (PicoOS never formats)
    uint64_t card_free_bytes;
    uint64_t card_capacity_bytes;
    bool time_valid;                  ///< wall clock has been set
    uint32_t unix_sec;                ///< local time (UTC+8 applied), valid if time_valid
} PosSysStatus;

void pos_sys_status(PosSysStatus* out);

/// One-shot message for the user, e.g. "画板 未响应，系统已重启" after a restart
/// caused by an app. Returns false if there is none. Taking it clears it.
bool pos_sys_take_notice(char* text, size_t text_size);

/* ---- Apps on the card ---- */

#define POS_APP_ID_MAX 64
#define POS_APP_NAME_MAX 64

typedef struct {
    char id[POS_APP_ID_MAX + 1];
    char name[POS_APP_NAME_MAX + 1];  ///< display name, already chosen so the font can show it
    char version[24];
    bool runnable;
    char reason[48];                  ///< why not runnable, user-facing Chinese, "" if runnable
    bool has_icon;                    ///< icon.g4 present with the right size
    bool disabled;                    ///< M5: stopped by the crash guard after 2 crashes / hangs in a row
    uint8_t crashes;                  ///< M5: consecutive crashes / hangs (0..2)
} PosAppInfo;

/// Number of apps from the last scan (0 without a card). Sorted by name.
int pos_apps_count(void);
/// Copy of entry `index`. False if out of range.
bool pos_apps_get(int index, PosAppInfo* out);
/// Increments on every rescan; compare to notice a new list.
uint32_t pos_apps_generation(void);
/// Scan the card now (also done automatically on card insert / removal).
esp_err_t pos_apps_rescan(void);
/// M5 (spec §4): clear the crash count of app `index` and enable it again (`enabled`
/// true), or disable it (false, tests). Logs "app enabled <id>". Desktop thread only.
esp_err_t pos_apps_set_enabled(int index, bool enabled);
/// Read the 96 x 96 icon (4608 bytes, pos_canvas_bitmap_g4 layout).
esp_err_t pos_apps_load_icon(int index, uint8_t* out, size_t out_size);

/* ---- Loader ---- */

/// Start app `index`. On success the app is running and owns the screen when this
/// returns; the desktop gets PosSysEventAppExited when it ends. On failure nothing
/// is running and `reason` holds a short user-facing Chinese message (e.g.
/// "缺少接口 esp_restart", "程序文件不完整").
esp_err_t pos_loader_launch(int index, char* reason, size_t reason_size);
bool pos_loader_running(void);

/* ==== M2.2 (docs/03_design/M2_2_实施规格.md) ====
 * Everything below is called from the desktop thread. Calls marked "async" return
 * at once; the result arrives as a system event. No call here blocks longer than
 * stated.
 */

/* ---- System information (spec §3) ---- */

typedef struct {
    /* firmware */
    char os_version[16];          ///< PROJECT_VER, e.g. "0.4.0" (esp_app_desc_t.version)
    char build[32];               ///< "Dec 15 2026 20:30" from the app description
    char idf_version[24];
    uint32_t uptime_sec;
    int reset_reason;             ///< esp_reset_reason() of this boot
    /* processor */
    bool cpu_load_valid;          ///< false on the first call (needs two samples)
    uint8_t cpu_load_pct[2];      ///< per core, since the previous call
    uint16_t cpu_mhz;
    uint16_t task_count;
    /* memory, bytes */
    uint32_t internal_free, internal_total, internal_min_free;
    uint32_t psram_free, psram_total, psram_min_free;
    bool app_running;
    uint32_t app_heap_used, app_heap_total;   ///< the app region; used = 0 with no app
    uint32_t firmware_bytes, firmware_partition_bytes;
    /* chip */
    char chip_model[16];          ///< "ESP32-S3"
    uint8_t chip_rev_major, chip_rev_minor;
    uint8_t cores;
    uint32_t flash_bytes;
    uint8_t mac[6];
    /* board (pos_hal board info, read-only) */
    bool display_ok, touch_ok, pmu_ok, imu_ok;
    bool guard_ok, guard_sealed;
    uint32_t guard_denied;
    int vcom_mv;                  ///< in effect; read from the PMU, never written
    bool vcom_from_pmu;
    uint8_t pmu_fw[3];
    uint8_t i2c_online, i2c_total;
    /* display statistics */
    uint32_t disp_presents, disp_promoted, disp_underruns;
    int pclk_mhz;
    /* power */
    bool power_valid;
    uint16_t battery_mv;
    uint16_t soc_permille;
    bool charging, charge_full;
    int16_t pmu_temp_centi;
    uint32_t pmu_faults;
} PosSysInfo;

/// Fill everything. Takes < 50 ms.
void pos_sys_info(PosSysInfo* out);
/// PROJECT_VER, e.g. "0.4.0". Cheap, and valid before pos_services_init (boot screen).
const char* pos_sys_os_version(void);
/// The "系统" tile value: true when display, touch, PMU and IMU are up, the gate
/// self-tests passed, the gate is sealed and all I2C chips answered.
bool pos_sys_healthy(void);

/* ---- TF card details (spec §4) ---- */

typedef struct {
    bool present, mounted, needs_format;
    char name[8];
    uint64_t capacity_bytes, free_bytes;
    uint8_t fat_type;             ///< 12 / 16 / 32, 0 = unknown (exFAT is never mounted)
    uint32_t cluster_bytes;
    uint32_t apps_count;
    uint64_t apps_bytes;          ///< everything under /PicoOS/apps
    uint32_t log_bytes;           ///< events.log + events.old.log
} PosCardDetail;

/// Walks /PicoOS/apps; up to ~300 ms. ESP_ERR_INVALID_STATE without a mounted card
/// (the presence fields are still filled).
esp_err_t pos_card_detail(PosCardDetail* out);

typedef struct {
    bool done;                    ///< false while running or never run
    esp_err_t err;
    uint32_t write_kib_s, read_kib_s;
} PosCardSpeed;

/// async: writes, reads back and deletes a 1 MiB file /PicoOS/system/.speed.tmp.
/// ESP_ERR_INVALID_STATE without a card or while an app runs; ESP_ERR_NOT_FINISHED
/// if a test is already running. PosSysEventCardTest when done.
esp_err_t pos_card_speed_start(void);
void pos_card_speed_result(PosCardSpeed* out);

/* ---- Network and time (spec §5) ---- */

#define POS_NET_SSID_MAX 32
#define POS_NET_PASS_MAX 64
#define POS_NET_SCAN_MAX 24

typedef enum {
    PosNetIdle = 0,
    PosNetScanning,
    PosNetConnecting,
    PosNetSyncing,
} PosNetActivity;

typedef enum {
    PosNetResultNone = 0,         ///< nothing tried since boot
    PosNetResultOk,
    PosNetResultNoConfig,         ///< no saved network
    PosNetResultNotFound,         ///< the network was not seen
    PosNetResultAuthFailed,       ///< wrong password
    PosNetResultNoIp,             ///< associated but no address
    PosNetResultNtpTimeout,
    PosNetResultCancelled,        ///< stopped by a lock or a shutdown
    PosNetResultStorage,          ///< NVS not usable: cannot save (never erased)
    PosNetResultError,
} PosNetResult;

typedef struct {
    char ssid[POS_NET_SSID_MAX + 1];
    int8_t rssi;
    bool secured;
    bool saved;                   ///< M3.5: this SSID is in the saved list (connect without a password)
} PosNetAp;

typedef struct {
    bool available;               ///< Wi-Fi and NVS usable
    bool configured;              ///< at least one network is saved
    bool connected;               ///< associated and has an IPv4 address
    int8_t rssi;                  ///< current AP RSSI in dBm when connected, 0 if unknown
    char ssid[POS_NET_SSID_MAX + 1];
    PosNetActivity activity;
    PosNetResult last_result;     ///< of the last connect / sync
    bool ever_synced;             ///< since boot
    uint32_t last_sync_local;     ///< local time of the last good sync
    int32_t last_offset_sec;      ///< correction applied by that sync
} PosNetStatus;

void pos_net_status(PosNetStatus* out);
/// async: PosSysEventNet when the list is ready. ESP_ERR_NOT_FINISHED when busy.
esp_err_t pos_net_scan_start(void);
/// Copy of the last scan, strongest first, duplicates merged. Returns the count.
int pos_net_scan_results(PosNetAp* out, int max);
/// async: connect; on success save the network (NVS) and stay connected (no SNTP).
/// `password` may be "" for an open network. Never logged.
esp_err_t pos_net_connect_start(const char* ssid, const char* password);
/// async: connect to the saved NVS network without running SNTP.
esp_err_t pos_net_reconnect_start(void);
/// async: disconnect and power down Wi-Fi; disables auto-reconnect until user reconnects or reboots.
esp_err_t pos_net_disconnect(void);
/// async: sync the time over the active Wi-Fi connection (requires connected == true).
esp_err_t pos_net_sync_start(void);
/// Delete the saved network (and disconnect if connected).
esp_err_t pos_net_forget(void);

/* ---- M3.5: several saved networks (M3 spec §5) ----
 * Up to POS_NET_SAVED_MAX networks are kept in NVS "picoos_net". The M2.2 single
 * entry is copied into the list on first boot (the old keys are left in place,
 * nothing is erased). pos_net_connect_start() adds / updates an entry on success;
 * pos_net_forget() forgets the network in PosNetStatus.ssid.
 * With PosSettingWifiAuto on, whenever the device is not asleep (locked or not, M4 §4.5), Wi-Fi is not
 * connected and the user did not press "断开", the service scans periodically and
 * connects the saved network with the strongest signal. */
#define POS_NET_SAVED_MAX 5
/// Saved SSIDs, most recently connected first. Returns the count (<= max).
int pos_net_saved_list(char ssids[][POS_NET_SSID_MAX + 1], int max);
/// async: connect a saved network with its stored password (no password entry).
esp_err_t pos_net_connect_saved(const char* ssid);
/// Forget one saved network (disconnects first if it is the current one).
esp_err_t pos_net_forget_ssid(const char* ssid);

/// Idle auto-lock timeout in seconds (0 = never lock; default 300).
/// M3: same as pos_setting_get(PosSettingLockTimeoutSec).
uint32_t pos_lock_timeout_get(void);
/// M3: same as pos_setting_set(PosSettingLockTimeoutSec, seconds).
esp_err_t pos_lock_timeout_set(uint32_t seconds);

/// Set the clock by hand: local time (UTC+8), seconds included. Writes the PMU RTC.
esp_err_t pos_time_set_local(uint32_t local_unix);

/* ==== M3 (docs/03_design/M3_实施规格.md) ==== */

/* ---- Settings service (spec §2) ----
 * One u32 per setting in NVS namespace "picoos_cfg" (never erased; a missing or
 * invalid value reads as the default). Callable from any thread. A successful
 * change is logged ("setting <key>=<value>") and posts PosSysEventSettings.
 */

typedef enum {
    PosSleepTierLight = 0,       ///< ESP light sleep; the power key unlocks (pickup only wakes)
    PosSleepTierSoft = 1,        ///< PMU soft sleep, host off; a short press boots
    PosSleepTierOff = 2,         ///< power-off, host off; a long press boots
} PosSleepTier;

typedef enum {
    PosSettingLockTimeoutSec = 0,  ///< idle auto-lock: 30, 60, 180, 300 (default), 600, 0 = never
    PosSettingSleepTier,           ///< PosSleepTier entered PosSettingSleepAfterSec after a lock (M4); default Light
    PosSettingPickupWake,          ///< 1 (default): pickup wakes the light sleep (never unlocks)
    PosSettingAutoOffMin,          ///< locked in light sleep this long -> shut down: 0 = never, 30, 60, 120 (default), 240
    PosSettingWifiAuto,            ///< 1 (default): connect the saved network at boot and after a wake
    PosSettingTimeAutoSync,        ///< 1 (default): SNTP after each auto-connect, then every 6 h while connected
    PosSettingSound,               ///< M3.4: 1 (default): sounds on; 0 silences everything, apps included
    PosSettingKeyClick,            ///< M3.4: 1: short click on key presses and taps; default 0
    PosSettingBootTune,            ///< M3.4: PosTune played after the boot screen; default PosTuneOriginal
    PosSettingShutdownTune,        ///< M3.4: PosTune played before power-off; default PosTuneOriginal
    PosSettingLink,                ///< M4: 1: PicoLink server on while Wi-Fi is connected; default 0
    PosSettingSleepAfterSec,       ///< M4 (2026-12-20): locked this long -> sleep (PosSettingSleepTier; Wi-Fi off): 0 = at once, 60, 300 (default), 600, 1800. Locking alone keeps Wi-Fi
    PosSettingCount
} PosSettingId;

/// Tunes for boot / shutdown (M3.4). The classical ones are public-domain melodies.
typedef enum {
    PosTuneNone = 0,             ///< silent
    PosTuneOriginal = 1,         ///< PicoOS jingle (boot: rising, shutdown: falling)
    PosTuneOdeToJoy = 2,         ///< Beethoven, Symphony No. 9 (1824)
    PosTuneFurElise = 3,         ///< Beethoven, Für Elise (1810)
    PosTuneGrandeValse = 4,      ///< Tárrega, Gran Vals (1902)
    PosTuneCount
} PosTune;

/// Current value (the default when never set or unreadable).
uint32_t pos_setting_get(PosSettingId id);
/// Validate, store (NVS commit) and announce. ESP_ERR_INVALID_ARG for a value not in
/// the allowed list. The value takes effect even if NVS fails (returned error).
esp_err_t pos_setting_set(PosSettingId id, uint32_t value);
/// Allowed values in display order. Fills up to `max`, returns the total count.
int pos_setting_choices(PosSettingId id, uint32_t* out, int max);

/* ---- M3.4: sound service (M3 spec §6) ----
 * One sound thread plays note lists through pos_hal_buzzer_tone (square wave, no
 * volume control). Everything is silent while PosSettingSound is 0. */

typedef enum {
    PosSoundKey = 0,             ///< key click; only when PosSettingKeyClick is 1
    PosSoundLock,
    PosSoundUnlock,
    PosSoundNotice,              ///< a notice / dialog appeared
    PosSoundError,
    PosSoundBatteryLow,
    PosSoundBoot,                ///< PosSettingBootTune
    PosSoundShutdown,            ///< PosSettingShutdownTune
    PosSoundCueCount
} PosSoundCue;

/// async: queue a cue. A new cue replaces anything still playing except Boot /
/// Shutdown, which are not interrupted by Key clicks.
void pos_sound_cue(PosSoundCue cue);
/// Play a cue and wait until it ends or timeout_ms passes (shutdown uses this
/// before cutting power). Returns at once when sound is off.
void pos_sound_cue_wait(PosSoundCue cue, uint32_t timeout_ms);
/// Preview a tune (settings page), regardless of the boot / shutdown settings.
void pos_sound_preview(PosTune tune, bool shutdown_variant);
/// Stop everything; the pin is left low.
void pos_sound_stop(void);
bool pos_sound_busy(void);

#ifdef __cplusplus
}
#endif
