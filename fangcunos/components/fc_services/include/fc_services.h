/*
 * fc_services: what the desktop, the boot screen and main/ use (M2 spec §6).
 *
 * Contract header, written by the acceptance side. Not part of the app ABI.
 *
 * Services (all in this component): gui (screen ownership and presents), input
 * (touch, keys, power key, card polling), power (lock and wake), apps (scan of
 * /sdcard/FangCun/apps), loader (run one app from the card), event log.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "fc_api.h"
#include "fc_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Start-up, called by main/ in this order ---- */

/// Font, canvases, gui. After fc_hal_board_init(). The desktop canvas exists from
/// here on and the boot screen is drawn on it.
esp_err_t fc_services_init_display(void);
/// Waits up to 3 s for the card probe and mounts the card if one is present.
/// ESP_OK also when there is no card.
esp_err_t fc_services_start_storage(void);
/// Input thread, power handling, loader, event log. Writes "boot ..." to the log.
esp_err_t fc_services_start_runtime(void);

/* ---- gui: the desktop's screen ---- */

/// The desktop's full-screen canvas.
FcCanvas* fc_gui_desktop_canvas(void);
/// Show the desktop canvas. Same rules as fc_app_update(), including "first update
/// after (re)gaining the screen is Page" (M2.1) and "the very first update of the
/// boot is a clear plus a full refresh from white". ESP_OK without drawing while the
/// desktop does not own the screen.
/// Unlike apps, the desktop may pass `area` with FcRefreshPage: only that area is
/// refreshed (GL16), the rest of the panel is left as it is (2026-12-16).
esp_err_t fc_gui_desktop_update(FcRefresh mode, const FcRect* area);
/// 0.6.4: press feedback. Shows `area` of the desktop canvas with the official 8-frame
/// follow DU (about 50 ms, black and white only, does not count towards the GC16
/// promotion). Draw the feedback in pure black / white. ESP_OK without drawing while
/// the desktop does not own the screen; a whole-canvas Page when the panel does not
/// show the desktop yet.
esp_err_t fc_gui_desktop_feedback(const FcRect* area);

/* ---- Events for the desktop ----
 *
 * Same FcEvent structure as apps. The desktop receives touch and left / right key
 * events while it owns the screen, plus the system events below (types >= 0x80,
 * never delivered to apps).
 */
typedef enum {
    FcSysEventHome = 0x80,          ///< middle key (short or long) while the desktop is in front: straight to the home page
    /* The left key reaches the desktop as FcEventBack (one step back, M2.3); the
     * right key as FcEventKeyShort / KeyLong with FcKeyRight, which the desktop ignores. */
    FcSysEventResume = 0x81,        ///< woke from a lock; the canvas was repainted as it was
    FcSysEventMinute = 0x82,        ///< wall-clock minute changed (or 60 s passed if the clock is not set)
    FcSysEventStatus = 0x83,        ///< battery / charge / card state changed: re-read fc_sys_status()
    FcSysEventAppsChanged = 0x84,   ///< the app list was rescanned (card inserted / removed)
    FcSysEventAppExited = 0x85,     ///< the running app has ended; the desktop owns the screen again
    FcSysEventNotice = 0x86,        ///< a notice is waiting: fc_sys_take_notice()
    FcSysEventNet = 0x87,           ///< network state changed (scan done, connect / sync result): fc_net_status()
    FcSysEventCardTest = 0x88,      ///< the card speed test finished: fc_card_speed_result()
    FcSysEventSettings = 0x89,      ///< M3: a setting changed: re-read fc_setting_get()
    FcSysEventLink = 0x8A,          ///< M4: a FCLink prompt opened or closed: fc_link_prompt_current() (include_sys/fc_link_sys.h)
} FcSysEventType;

bool fc_desktop_next_event(FcEvent* event, uint32_t timeout_ms);

/* ---- Status ---- */

typedef struct {
    bool battery_valid;
    uint8_t battery_percent;          ///< 0..100
    bool charging;
    bool charge_full;
    bool card_present;
    bool card_mounted;
    bool card_needs_format;           ///< present but not FAT32 (FangCunOS never formats)
    uint64_t card_free_bytes;
    uint64_t card_capacity_bytes;
    bool time_valid;                  ///< wall clock has been set
    uint32_t unix_sec;                ///< local time (UTC+8 applied), valid if time_valid
} FcSysStatus;

void fc_sys_status(FcSysStatus* out);

/// One-shot message for the user, e.g. "画板 未响应，系统已重启" after a restart
/// caused by an app. Returns false if there is none. Taking it clears it.
bool fc_sys_take_notice(char* text, size_t text_size);

/* ---- Apps on the card ---- */

#define FC_APP_ID_MAX 64
#define FC_APP_NAME_MAX 64

typedef struct {
    char id[FC_APP_ID_MAX + 1];
    char name[FC_APP_NAME_MAX + 1];  ///< display name, already chosen so the font can show it
    char version[24];
    bool runnable;
    char reason[48];                  ///< why not runnable, user-facing Chinese, "" if runnable
    bool has_icon;                    ///< icon.g4 present with the right size
    bool disabled;                    ///< M5: stopped by the crash guard after 2 crashes / hangs in a row
    uint8_t crashes;                  ///< M5: consecutive crashes / hangs (0..2)
} FcAppInfo;

/// Number of apps from the last scan (0 without a card). Sorted by name.
int fc_apps_count(void);
/// Copy of entry `index`. False if out of range.
bool fc_apps_get(int index, FcAppInfo* out);
/// Increments on every rescan; compare to notice a new list.
uint32_t fc_apps_generation(void);
/// Scan the card now (also done automatically on card insert / removal).
esp_err_t fc_apps_rescan(void);
/// M5 (spec §4): clear the crash count of app `index` and enable it again (`enabled`
/// true), or disable it (false, tests). Logs "app enabled <id>". Desktop thread only.
esp_err_t fc_apps_set_enabled(int index, bool enabled);
/// Read the 96 x 96 icon (4608 bytes, fc_canvas_bitmap_g4 layout).
esp_err_t fc_apps_load_icon(int index, uint8_t* out, size_t out_size);

/* ---- Loader ---- */

/// Start app `index`. On success the app is running and owns the screen when this
/// returns; the desktop gets FcSysEventAppExited when it ends. On failure nothing
/// is running and `reason` holds a short user-facing Chinese message (e.g.
/// "缺少接口 esp_restart", "程序文件不完整").
esp_err_t fc_loader_launch(int index, char* reason, size_t reason_size);
bool fc_loader_running(void);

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
    /* board (fc_hal board info, read-only) */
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
} FcSysInfo;

/// Fill everything. Takes < 50 ms.
void fc_sys_info(FcSysInfo* out);
/// PROJECT_VER, e.g. "0.4.0". Cheap, and valid before fc_services_init (boot screen).
const char* fc_sys_os_version(void);
/// The "系统" tile value: true when display, touch, PMU and IMU are up, the gate
/// self-tests passed, the gate is sealed and all I2C chips answered.
bool fc_sys_healthy(void);

/* ---- TF card details (spec §4) ---- */

typedef struct {
    bool present, mounted, needs_format;
    char name[8];
    uint64_t capacity_bytes, free_bytes;
    uint8_t fat_type;             ///< 12 / 16 / 32, 0 = unknown (exFAT is never mounted)
    uint32_t cluster_bytes;
    uint32_t apps_count;
    uint64_t apps_bytes;          ///< everything under /FangCun/apps
    uint32_t log_bytes;           ///< events.log + events.old.log
} FcCardDetail;

/// Walks /FangCun/apps; up to ~300 ms. ESP_ERR_INVALID_STATE without a mounted card
/// (the presence fields are still filled).
esp_err_t fc_card_detail(FcCardDetail* out);

typedef struct {
    bool done;                    ///< false while running or never run
    esp_err_t err;
    uint32_t write_kib_s, read_kib_s;
} FcCardSpeed;

/// async: writes, reads back and deletes a 1 MiB file /FangCun/system/.speed.tmp.
/// ESP_ERR_INVALID_STATE without a card or while an app runs; ESP_ERR_NOT_FINISHED
/// if a test is already running. FcSysEventCardTest when done.
esp_err_t fc_card_speed_start(void);
void fc_card_speed_result(FcCardSpeed* out);

/* ---- Network and time (spec §5) ---- */

#define FC_NET_SSID_MAX 32
#define FC_NET_PASS_MAX 64
#define FC_NET_SCAN_MAX 24

typedef enum {
    FcNetIdle = 0,
    FcNetScanning,
    FcNetConnecting,
    FcNetSyncing,
} FcNetActivity;

typedef enum {
    FcNetResultNone = 0,         ///< nothing tried since boot
    FcNetResultOk,
    FcNetResultNoConfig,         ///< no saved network
    FcNetResultNotFound,         ///< the network was not seen
    FcNetResultAuthFailed,       ///< wrong password
    FcNetResultNoIp,             ///< associated but no address
    FcNetResultNtpTimeout,
    FcNetResultCancelled,        ///< stopped by a lock or a shutdown
    FcNetResultStorage,          ///< NVS not usable: cannot save (never erased)
    FcNetResultError,
} FcNetResult;

typedef struct {
    char ssid[FC_NET_SSID_MAX + 1];
    int8_t rssi;
    bool secured;
    bool saved;                   ///< M3.5: this SSID is in the saved list (connect without a password)
} FcNetAp;

typedef struct {
    bool available;               ///< Wi-Fi and NVS usable
    bool configured;              ///< at least one network is saved
    bool connected;               ///< associated and has an IPv4 address
    int8_t rssi;                  ///< current AP RSSI in dBm when connected, 0 if unknown
    char ssid[FC_NET_SSID_MAX + 1];
    FcNetActivity activity;
    FcNetResult last_result;     ///< of the last connect / sync
    bool ever_synced;             ///< since boot
    uint32_t last_sync_local;     ///< local time of the last good sync
    int32_t last_offset_sec;      ///< correction applied by that sync
} FcNetStatus;

void fc_net_status(FcNetStatus* out);
/// async: FcSysEventNet when the list is ready. ESP_ERR_NOT_FINISHED when busy.
esp_err_t fc_net_scan_start(void);
/// Copy of the last scan, strongest first, duplicates merged. Returns the count.
int fc_net_scan_results(FcNetAp* out, int max);
/// async: connect; on success save the network (NVS) and stay connected (no SNTP).
/// `password` may be "" for an open network. Never logged.
esp_err_t fc_net_connect_start(const char* ssid, const char* password);
/// async: connect to the saved NVS network without running SNTP.
esp_err_t fc_net_reconnect_start(void);
/// async: disconnect and power down Wi-Fi; disables auto-reconnect until user reconnects or reboots.
esp_err_t fc_net_disconnect(void);
/// async: sync the time over the active Wi-Fi connection (requires connected == true).
esp_err_t fc_net_sync_start(void);
/// Delete the saved network (and disconnect if connected).
esp_err_t fc_net_forget(void);

/* ---- M3.5: several saved networks (M3 spec §5) ----
 * Up to FC_NET_SAVED_MAX networks are kept in NVS "fangcun_net". The M2.2 single
 * entry is copied into the list on first boot (the old keys are left in place,
 * nothing is erased). fc_net_connect_start() adds / updates an entry on success;
 * fc_net_forget() forgets the network in FcNetStatus.ssid.
 * With FcSettingWifiAuto on, whenever the device is not asleep (locked or not, M4 §4.5), Wi-Fi is not
 * connected and the user did not press "断开", the service scans periodically and
 * connects the saved network with the strongest signal. */
#define FC_NET_SAVED_MAX 5
/// Saved SSIDs, most recently connected first. Returns the count (<= max).
int fc_net_saved_list(char ssids[][FC_NET_SSID_MAX + 1], int max);
/// async: connect a saved network with its stored password (no password entry).
esp_err_t fc_net_connect_saved(const char* ssid);
/// Forget one saved network (disconnects first if it is the current one).
esp_err_t fc_net_forget_ssid(const char* ssid);

/// Idle auto-lock timeout in seconds (0 = never lock; default 300).
/// M3: same as fc_setting_get(FcSettingLockTimeoutSec).
uint32_t fc_lock_timeout_get(void);
/// M3: same as fc_setting_set(FcSettingLockTimeoutSec, seconds).
esp_err_t fc_lock_timeout_set(uint32_t seconds);

/// Set the clock by hand: local time (UTC+8), seconds included. Writes the PMU RTC.
esp_err_t fc_time_set_local(uint32_t local_unix);

/* ==== M3 (docs/03_design/M3_实施规格.md) ==== */

/* ---- Settings service (spec §2) ----
 * One u32 per setting in NVS namespace "fangcun_cfg" (never erased; a missing or
 * invalid value reads as the default). Callable from any thread. A successful
 * change is logged ("setting <key>=<value>") and posts FcSysEventSettings.
 */

typedef enum {
    FcSleepTierLight = 0,       ///< ESP light sleep; the power key unlocks (pickup only wakes)
    FcSleepTierSoft = 1,        ///< PMU soft sleep, host off; a short press boots
    FcSleepTierOff = 2,         ///< power-off, host off; a long press boots
} FcSleepTier;

typedef enum {
    FcSettingLockTimeoutSec = 0,  ///< idle auto-lock: 30, 60, 180, 300 (default), 600, 0 = never
    FcSettingSleepTier,           ///< FcSleepTier entered FcSettingSleepAfterSec after a lock (M4); default Light
    FcSettingPickupWake,          ///< 1 (default): pickup wakes the light sleep (never unlocks)
    FcSettingAutoOffMin,          ///< locked in light sleep this long -> shut down: 0 = never, 30, 60, 120 (default), 240
    FcSettingWifiAuto,            ///< 1 (default): connect the saved network at boot and after a wake
    FcSettingTimeAutoSync,        ///< 1 (default): SNTP after each auto-connect, then every 6 h while connected
    FcSettingSound,               ///< M3.4: 1 (default): sounds on; 0 silences everything, apps included
    FcSettingKeyClick,            ///< M3.4: 1: short click on key presses and taps; default 0
    FcSettingBootTune,            ///< M3.4: FcTune played after the boot screen; default FcTuneOriginal
    FcSettingShutdownTune,        ///< M3.4: FcTune played before power-off; default FcTuneOriginal
    FcSettingLink,                ///< M4: 1: FCLink server on while Wi-Fi is connected; default 0
    FcSettingSleepAfterSec,       ///< M4 (2026-12-20): locked this long -> sleep (FcSettingSleepTier; Wi-Fi off): 0 = at once, 60, 300 (default), 600, 1800. Locking alone keeps Wi-Fi
    FcSettingPageStyle,           ///< 0.6.5 display: page refreshes 0 = 16 grays (default), 1 = 8 grays (faster), 2 = black/white (fastest)
    FcSettingClearEvery,          ///< 0.6.5 display: full GC16 clear after this many soft refreshes: 7, 14 (default), 30, 0 = never
    FcSettingCount
} FcSettingId;

/// Tunes for boot / shutdown (M3.4). The classical ones are public-domain melodies.
typedef enum {
    FcTuneNone = 0,             ///< silent
    FcTuneOriginal = 1,         ///< FangCunOS jingle (boot: rising, shutdown: falling)
    FcTuneOdeToJoy = 2,         ///< Beethoven, Symphony No. 9 (1824)
    FcTuneFurElise = 3,         ///< Beethoven, Für Elise (1810)
    FcTuneGrandeValse = 4,      ///< Tárrega, Gran Vals (1902)
    FcTuneCount
} FcTune;

/// Current value (the default when never set or unreadable).
uint32_t fc_setting_get(FcSettingId id);
/// Validate, store (NVS commit) and announce. ESP_ERR_INVALID_ARG for a value not in
/// the allowed list. The value takes effect even if NVS fails (returned error).
esp_err_t fc_setting_set(FcSettingId id, uint32_t value);
/// Allowed values in display order. Fills up to `max`, returns the total count.
int fc_setting_choices(FcSettingId id, uint32_t* out, int max);

/* ---- M3.4: sound service (M3 spec §6) ----
 * One sound thread plays note lists through fc_hal_buzzer_tone (square wave, no
 * volume control). Everything is silent while FcSettingSound is 0. */

typedef enum {
    FcSoundKey = 0,             ///< key click; only when FcSettingKeyClick is 1
    FcSoundLock,
    FcSoundUnlock,
    FcSoundNotice,              ///< a notice / dialog appeared
    FcSoundError,
    FcSoundBatteryLow,
    FcSoundBoot,                ///< FcSettingBootTune
    FcSoundShutdown,            ///< FcSettingShutdownTune
    FcSoundCueCount
} FcSoundCue;

/// async: queue a cue. A new cue replaces anything still playing except Boot /
/// Shutdown, which are not interrupted by Key clicks.
void fc_sound_cue(FcSoundCue cue);
/// Play a cue and wait until it ends or timeout_ms passes (shutdown uses this
/// before cutting power). Returns at once when sound is off.
void fc_sound_cue_wait(FcSoundCue cue, uint32_t timeout_ms);
/// Preview a tune (settings page), regardless of the boot / shutdown settings.
void fc_sound_preview(FcTune tune, bool shutdown_variant);
/// Stop everything; the pin is left low.
void fc_sound_stop(void);
bool fc_sound_busy(void);

#ifdef __cplusplus
}
#endif
