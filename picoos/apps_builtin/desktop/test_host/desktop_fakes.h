/*
 * Fake pos_ui / pos_services world for the desktop flow tests (desktop_fakes.c).
 */
#pragma once

#include "desktop_logic.h"
#include "pos_link.h"
#include "pos_link_sys.h"
#include "pos_log.h"
#include "pos_services.h"

#define FAKE_MAX_APPS 64
#define FAKE_MAX_UPDATES 32
#define FAKE_MAX_TEXTS 256

typedef struct {
    PosRefresh mode;
    bool has_area;
    DlRect area;
} FakeUpdate;

typedef struct {
    PosSysStatus status;
    PosAppInfo apps[FAKE_MAX_APPS];
    int app_count;
    uint32_t generation;
    char notice[128];
    char launch_fail_reason[64];   ///< non-empty: pos_loader_launch fails with it
    int launch_calls;
    int launched_index;
    int enable_calls;              ///< M5: pos_apps_set_enabled(…, true)
    int enabled_index;
    bool running;
    int icons_drawn;
    int icon_loads;
    bool icon_load_ok;             ///< pos_apps_load_icon succeeds

    // M2.2 services
    PosSysInfo sys;
    int sys_reads;
    bool healthy;
    PosCardDetail card;
    int card_reads;
    PosCardSpeed speed;
    esp_err_t speed_start_err;
    int speed_starts;
    PosNetStatus net;
    PosNetAp aps[POS_NET_SCAN_MAX];
    int ap_count;
    esp_err_t scan_err;
    int scan_starts;
    esp_err_t connect_err;
    int connect_calls;
    int reconnect_calls;
    int disconnect_calls;
    char connect_ssid[POS_NET_SSID_MAX + 1];
    char connect_pass[POS_NET_PASS_MAX + 1];
    esp_err_t sync_err;
    int sync_calls;
    int forget_calls;
    // M3.5 saved networks, most recent first
    char saved[POS_NET_SAVED_MAX][POS_NET_SSID_MAX + 1];
    int saved_n;
    int connect_saved_calls;
    char forgot_ssid[POS_NET_SSID_MAX + 1];
    // M3.4 sound previews
    int previews;
    int preview_tune;
    bool preview_shutdown;
    uint32_t lock_timeout_sec;
    int lock_timeout_sets;
    // M3 settings service (the lock timeout stays in lock_timeout_sec)
    uint32_t settings[PosSettingCount];
    int setting_sets;              ///< pos_setting_set calls, lock timeout included
    esp_err_t setting_err;         ///< returned by pos_setting_set / pos_lock_timeout_set (value still taken)
    esp_err_t time_err;
    int time_sets;
    uint32_t time_set_value;

    // M4 PicoLink
    PosLinkStatus link;
    esp_err_t unpair_err;
    int unpair_calls;
    bool prompt_shown;
    PosLinkPrompt prompt;
    int replies;
    uint32_t reply_id;
    PosLinkAnswer reply_answer;

    FakeUpdate updates[FAKE_MAX_UPDATES];
    int update_count;
    char texts[FAKE_MAX_TEXTS][96];
    int text_count;
} FakeWorld;

extern FakeWorld fake;

void fake_reset(void);
/// n apps named "应用00".., the one at `unrunnable_index` (or none if -1) cannot run.
void fake_set_apps(int n, int unrunnable_index);
/// Add a scan result.
void fake_add_ap(const char* ssid, int rssi, bool secured);
/// Add a saved network (most recent first); also sets net.configured / net.ssid.
void fake_save_network(const char* ssid);
/// M4: the system shows / closes a PicoLink prompt (the test then sends PosSysEventLink).
void fake_prompt_pair(uint32_t id, const char* host, const char* code);
void fake_prompt_ota(uint32_t id, const char* version);
void fake_prompt_close(void);
/// Forget recorded updates and texts.
void fake_clear_log(void);
/// True if a text call since the last fake_clear_log() drew exactly `text`.
bool fake_drew(const char* text);
