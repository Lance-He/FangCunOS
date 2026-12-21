/*
 * Fake fc_ui / fc_services world for the desktop flow tests (desktop_fakes.c).
 */
#pragma once

#include "desktop_logic.h"
#include "fc_link.h"
#include "fc_link_sys.h"
#include "fc_log.h"
#include "fc_services.h"

#define FAKE_MAX_APPS 64
#define FAKE_MAX_UPDATES 32
#define FAKE_MAX_TEXTS 256

/// 0.6.4: fc_gui_desktop_feedback() is recorded as an update with this mode.
#define FAKE_REFRESH_FEEDBACK 9

typedef struct {
    FcRefresh mode;
    bool has_area;
    DlRect area;
} FakeUpdate;

typedef struct {
    FcSysStatus status;
    FcAppInfo apps[FAKE_MAX_APPS];
    int app_count;
    uint32_t generation;
    char notice[128];
    char launch_fail_reason[64];   ///< non-empty: fc_loader_launch fails with it
    int launch_calls;
    int launched_index;
    int enable_calls;              ///< M5: fc_apps_set_enabled(…, true)
    int enabled_index;
    bool running;
    int icons_drawn;
    int icon_loads;
    bool icon_load_ok;             ///< fc_apps_load_icon succeeds

    // M2.2 services
    FcSysInfo sys;
    int sys_reads;
    bool healthy;
    FcCardDetail card;
    int card_reads;
    FcCardSpeed speed;
    esp_err_t speed_start_err;
    int speed_starts;
    FcNetStatus net;
    FcNetAp aps[FC_NET_SCAN_MAX];
    int ap_count;
    esp_err_t scan_err;
    int scan_starts;
    esp_err_t connect_err;
    int connect_calls;
    int reconnect_calls;
    int disconnect_calls;
    char connect_ssid[FC_NET_SSID_MAX + 1];
    char connect_pass[FC_NET_PASS_MAX + 1];
    esp_err_t sync_err;
    int sync_calls;
    int forget_calls;
    // M3.5 saved networks, most recent first
    char saved[FC_NET_SAVED_MAX][FC_NET_SSID_MAX + 1];
    int saved_n;
    int connect_saved_calls;
    char forgot_ssid[FC_NET_SSID_MAX + 1];
    // M3.4 sound previews
    int previews;
    int preview_tune;
    bool preview_shutdown;
    uint32_t lock_timeout_sec;
    int lock_timeout_sets;
    // M3 settings service (the lock timeout stays in lock_timeout_sec)
    uint32_t settings[FcSettingCount];
    int setting_sets;              ///< fc_setting_set calls, lock timeout included
    esp_err_t setting_err;         ///< returned by fc_setting_set / fc_lock_timeout_set (value still taken)
    esp_err_t time_err;
    int time_sets;
    uint32_t time_set_value;

    // M4 FCLink
    FcLinkStatus link;
    esp_err_t unpair_err;
    int unpair_calls;
    bool prompt_shown;
    FcLinkPrompt prompt;
    int replies;
    uint32_t reply_id;
    FcLinkAnswer reply_answer;

    FakeUpdate updates[FAKE_MAX_UPDATES];
    int update_count;
    uint32_t millis;              ///< fc_app_millis()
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
/// M4: the system shows / closes a FCLink prompt (the test then sends FcSysEventLink).
void fake_prompt_pair(uint32_t id, const char* host, const char* code);
void fake_prompt_ota(uint32_t id, const char* version);
void fake_prompt_close(void);
/// Forget recorded updates and texts.
void fake_clear_log(void);
/// True if a text call since the last fake_clear_log() drew exactly `text`.
bool fake_drew(const char* text);
