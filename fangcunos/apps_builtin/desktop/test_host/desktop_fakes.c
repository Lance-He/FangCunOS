/*
 * Fakes of fc_ui, fc_services and fc_log for the desktop flow tests. They follow
 * the contract headers only; no other session's implementation is used.
 *
 * The canvas keeps real pixels for the rectangle primitives (so inversions can be
 * checked); text drawing records the strings it was asked to draw.
 */
#include "desktop_fakes.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

struct FcCanvas {
    uint8_t px[DL_SCREEN_H][DL_SCREEN_W];
};

static FcCanvas s_canvas;
FakeWorld fake;

void fake_reset(void) {
    memset(&fake, 0, sizeof fake);
    memset(&s_canvas, FC_GRAY_WHITE, sizeof s_canvas);
    fake.status.battery_valid = true;
    fake.status.battery_percent = 87;
    fake.status.card_present = true;
    fake.status.card_mounted = true;
    fake.status.card_free_bytes = 64000000000ull;
    fake.status.time_valid = true;
    fake.status.unix_sec = 1797343500u;   // 2026-12-15 14:05
    fake.generation = 1;
    fake.healthy = true;
    snprintf(fake.sys.os_version, sizeof fake.sys.os_version, "0.2");
    snprintf(fake.sys.build, sizeof fake.sys.build, "Dec 15 2026 20:30");
    snprintf(fake.sys.chip_model, sizeof fake.sys.chip_model, "ESP32-S3");
    fake.sys.cores = 2;
    fake.sys.cpu_mhz = 240;
    fake.sys.uptime_sec = 2 * 3600 + 13 * 60;
    fake.sys.reset_reason = 1;
    fake.card.present = true;
    fake.card.mounted = true;
    snprintf(fake.card.name, sizeof fake.card.name, "SD64G");
    fake.card.capacity_bytes = 64000000000ull;
    fake.card.free_bytes = 62000000000ull;
    fake.card.fat_type = 32;
    fake.card.cluster_bytes = 32768;
    fake.card.apps_count = 5;
    fake.card.apps_bytes = 36 * 1024;
    fake.card.log_bytes = 6963;
    fake.net.available = true;
    fake.lock_timeout_sec = 300;
    fake.settings[FcSettingSleepTier] = FcSleepTierLight;
    fake.settings[FcSettingPickupWake] = 1;
    fake.settings[FcSettingAutoOffMin] = 120;
    fake.settings[FcSettingWifiAuto] = 1;
    fake.settings[FcSettingTimeAutoSync] = 1;
    fake.settings[FcSettingSleepAfterSec] = 300;
    fake.settings[FcSettingSound] = 1;
    fake.settings[FcSettingKeyClick] = 0;
    fake.settings[FcSettingBootTune] = FcTuneOriginal;
    fake.settings[FcSettingShutdownTune] = FcTuneOriginal;
    fake.settings[FcSettingPageStyle] = 0;
    fake.settings[FcSettingClearEvery] = 14;
    fake.sys.imu_ok = true;
    fake.settings[FcSettingLink] = 0;
    fake.link.port = FC_LINK_HTTP_PORT;
}

/* ---- M4 FCLink ---- */

void fake_prompt_pair(uint32_t id, const char* host, const char* code) {
    memset(&fake.prompt, 0, sizeof fake.prompt);
    fake.prompt.kind = FcLinkPromptPair;
    fake.prompt.id = id;
    snprintf(fake.prompt.host, sizeof fake.prompt.host, "%s", host);
    snprintf(fake.prompt.code, sizeof fake.prompt.code, "%s", code);
    fake.prompt_shown = true;
}

void fake_prompt_ota(uint32_t id, const char* version) {
    memset(&fake.prompt, 0, sizeof fake.prompt);
    fake.prompt.kind = FcLinkPromptOta;
    fake.prompt.id = id;
    snprintf(fake.prompt.version, sizeof fake.prompt.version, "%s", version);
    fake.prompt_shown = true;
}

void fake_prompt_close(void) { fake.prompt_shown = false; }

void fc_link_status(FcLinkStatus* out) {
    *out = fake.link;
    out->enabled = fake.settings[FcSettingLink] != 0;
}

esp_err_t fc_link_unpair_all(void) {
    fake.unpair_calls++;
    if (fake.unpair_err == ESP_OK) fake.link.paired_hosts = 0;
    return fake.unpair_err;
}

bool fc_link_prompt_current(FcLinkPrompt* out) {
    if (!fake.prompt_shown) return false;
    if (out != NULL) *out = fake.prompt;
    return true;
}

void fc_link_prompt_reply(uint32_t id, FcLinkAnswer answer) {
    fake.replies++;
    fake.reply_id = id;
    fake.reply_answer = answer;
    if (fake.prompt_shown && fake.prompt.id == id) fake.prompt_shown = false;
}

void fake_add_ap(const char* ssid, int rssi, bool secured) {
    if (fake.ap_count >= FC_NET_SCAN_MAX) return;
    FcNetAp* ap = &fake.aps[fake.ap_count++];
    snprintf(ap->ssid, sizeof ap->ssid, "%s", ssid);
    ap->rssi = (int8_t)rssi;
    ap->secured = secured;
}

void fake_set_apps(int n, int unrunnable_index) {
    fake.app_count = n;
    for (int i = 0; i < n && i < FAKE_MAX_APPS; i++) {
        FcAppInfo* a = &fake.apps[i];
        memset(a, 0, sizeof *a);
        snprintf(a->id, sizeof a->id, "com.test.app%02d", i);
        snprintf(a->name, sizeof a->name, "应用%02d", i);
        snprintf(a->version, sizeof a->version, "1.0.%d", i);
        a->runnable = i != unrunnable_index;
        if (!a->runnable) snprintf(a->reason, sizeof a->reason, "不是本机型");
    }
}

bool fake_drew(const char* text) {
    for (int i = 0; i < fake.text_count; i++) {
        if (strcmp(fake.texts[i], text) == 0) return true;
    }
    return false;
}

void fake_clear_log(void) {
    fake.update_count = 0;
    fake.text_count = 0;
}

static void record_text(const char* s) {
    if (fake.text_count < FAKE_MAX_TEXTS) {
        snprintf(fake.texts[fake.text_count++], sizeof fake.texts[0], "%s", s);
    }
}

/* ---- fc_ui ---- */

int fc_canvas_width(const FcCanvas* c) { (void)c; return DL_SCREEN_W; }
int fc_canvas_height(const FcCanvas* c) { (void)c; return DL_SCREEN_H; }

void fc_canvas_clear(FcCanvas* c, uint8_t gray) {
    memset(c->px, gray > 15 ? 15 : gray, sizeof c->px);
}

void fc_canvas_pixel(FcCanvas* c, int x, int y, uint8_t gray) {
    if (x >= 0 && y >= 0 && x < DL_SCREEN_W && y < DL_SCREEN_H) c->px[y][x] = gray > 15 ? 15 : gray;
}

uint8_t fc_canvas_get_pixel(const FcCanvas* c, int x, int y) {
    if (x < 0 || y < 0 || x >= DL_SCREEN_W || y >= DL_SCREEN_H) return FC_GRAY_WHITE;
    return c->px[y][x];
}

void fc_canvas_fill_rect(FcCanvas* c, int x, int y, int w, int h, uint8_t gray) {
    for (int j = y; j < y + h; j++) {
        for (int i = x; i < x + w; i++) fc_canvas_pixel(c, i, j, gray);
    }
}

void fc_canvas_rect(FcCanvas* c, int x, int y, int w, int h, int t, uint8_t gray) {
    if (t <= 0) {
        fc_canvas_fill_rect(c, x, y, w, h, gray);
        return;
    }
    fc_canvas_fill_rect(c, x, y, w, t, gray);
    fc_canvas_fill_rect(c, x, y + h - t, w, t, gray);
    fc_canvas_fill_rect(c, x, y, t, h, gray);
    fc_canvas_fill_rect(c, x + w - t, y, t, h, gray);
}

void fc_canvas_round_rect(FcCanvas* c, int x, int y, int w, int h, int r, int t, uint8_t gray) {
    (void)r;
    fc_canvas_rect(c, x, y, w, h, t, gray);
}

void fc_canvas_line(FcCanvas* c, int x0, int y0, int x1, int y1, int t, uint8_t gray) {
    if (t < 1) t = 1;
    const int half = t / 2;
    int dx = x1 - x0;
    int dy = y1 - y0;
    const int steps = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    if (steps == 0) {
        fc_canvas_fill_rect(c, x0 - half, y0 - half, t, t, gray);
        return;
    }
    for (int i = 0; i <= steps; i++) {
        const int x = x0 + dx * i / steps;
        const int y = y0 + dy * i / steps;
        fc_canvas_fill_rect(c, x - half, y - half, t, t, gray);
    }
}

void fc_canvas_circle(FcCanvas* c, int cx, int cy, int r, int t, uint8_t gray) {
    if (r <= 0) return;
    const int r_out2 = r * r;
    const int r_in = (t <= 0 || t >= r) ? 0 : (r - t);
    const int r_in2 = r_in * r_in;
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            const int d2 = dx * dx + dy * dy;
            if (d2 <= r_out2 && (r_in == 0 || d2 >= r_in2)) fc_canvas_pixel(c, cx + dx, cy + dy, gray);
        }
    }
}

void fc_canvas_invert_rect(FcCanvas* c, int x, int y, int w, int h) {
    for (int j = y; j < y + h; j++) {
        for (int i = x; i < x + w; i++) fc_canvas_pixel(c, i, j, (uint8_t)(15 - fc_canvas_get_pixel(c, i, j)));
    }
}

void fc_canvas_bitmap_g4(FcCanvas* c, int x, int y, int w, int h, const uint8_t* data) {
    (void)c; (void)x; (void)y; (void)w; (void)h; (void)data;
    fake.icons_drawn++;
}

int fc_text_draw(FcCanvas* c, int x, int y, int size_px, FcFontStyle style, uint8_t gray, const char* s) {
    (void)c; (void)x; (void)y; (void)style; (void)gray;
    record_text(s);
    return (int)strlen(s) * size_px / 2;
}

int fc_text_width(int size_px, FcFontStyle style, const char* s) {
    (void)style;
    return (int)strlen(s) * size_px / 2;
}

int fc_text_line_height(int size_px) { return size_px * 5 / 4; }

int fc_text_draw_box(FcCanvas* c, FcRect box, int size_px, FcFontStyle style, uint8_t gray, FcAlign align,
                      const char* s) {
    (void)c; (void)box; (void)style; (void)gray; (void)align;
    record_text(s);
    return (int)strlen(s) * size_px / 2;
}

int fc_text_draw_wrapped(FcCanvas* c, FcRect box, int size_px, FcFontStyle style, uint8_t gray, FcAlign align,
                          int max_lines, const char* s) {
    (void)c; (void)box; (void)size_px; (void)style; (void)gray; (void)align; (void)max_lines;
    record_text(s);
    return 1;
}

bool fc_text_has_glyphs(const char* s) { (void)s; return true; }

/* ---- fc_services ---- */

FcCanvas* fc_gui_desktop_canvas(void) { return &s_canvas; }

esp_err_t fc_gui_desktop_update(FcRefresh mode, const FcRect* area) {
    if (fake.update_count < FAKE_MAX_UPDATES) {
        FakeUpdate* u = &fake.updates[fake.update_count++];
        u->mode = mode;
        u->has_area = area != NULL;
        if (area != NULL) u->area = (DlRect){ area->x, area->y, area->w, area->h };
    }
    return ESP_OK;
}

// 0.6.4: press feedback is recorded as an update with mode FAKE_REFRESH_FEEDBACK.
esp_err_t fc_gui_desktop_feedback(const FcRect* area) {
    return fc_gui_desktop_update((FcRefresh)FAKE_REFRESH_FEEDBACK, area);
}

uint32_t fc_app_millis(void) { return fake.millis; }

bool fc_desktop_next_event(FcEvent* event, uint32_t timeout_ms) {
    (void)event; (void)timeout_ms;
    return false;
}

void fc_sys_status(FcSysStatus* out) { *out = fake.status; }

bool fc_sys_take_notice(char* text, size_t size) {
    if (fake.notice[0] == '\0') return false;
    snprintf(text, size, "%s", fake.notice);
    fake.notice[0] = '\0';
    return true;
}

int fc_apps_count(void) { return fake.status.card_mounted ? fake.app_count : 0; }

bool fc_apps_get(int index, FcAppInfo* out) {
    if (index < 0 || index >= fc_apps_count()) return false;
    *out = fake.apps[index];
    return true;
}

uint32_t fc_apps_generation(void) { return fake.generation; }
esp_err_t fc_apps_rescan(void) { fake.generation++; return ESP_OK; }

esp_err_t fc_apps_load_icon(int index, uint8_t* out, size_t size) {
    (void)index; (void)out; (void)size;
    fake.icon_loads++;
    return fake.icon_load_ok ? ESP_OK : ESP_FAIL;
}

esp_err_t fc_loader_launch(int index, char* reason, size_t size) {
    fake.launched_index = index;
    fake.launch_calls++;
    if (fake.launch_fail_reason[0] != '\0') {
        snprintf(reason, size, "%s", fake.launch_fail_reason);
        return ESP_FAIL;
    }
    fake.running = true;
    return ESP_OK;
}

bool fc_loader_running(void) { return fake.running; }

esp_err_t fc_apps_set_enabled(int index, bool enabled) {
    if (index < 0 || index >= fc_apps_count()) return ESP_ERR_NOT_FOUND;
    if (enabled) fake.enable_calls++;
    fake.enabled_index = index;
    fake.apps[index].disabled = !enabled;
    fake.apps[index].crashes = enabled ? 0 : 2;
    fake.generation++;
    return ESP_OK;
}

/* ---- fc_services M2.2 ---- */

const char* fc_sys_os_version(void) { return fake.sys.os_version; }

void fc_sys_info(FcSysInfo* out) {
    fake.sys_reads++;
    *out = fake.sys;
    fake.sys.cpu_load_valid = true;   // the second read has a load
}

bool fc_sys_healthy(void) { return fake.healthy; }

esp_err_t fc_card_detail(FcCardDetail* out) {
    fake.card_reads++;
    *out = fake.card;
    return fake.card.mounted ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t fc_card_speed_start(void) {
    fake.speed_starts++;
    if (fake.speed_start_err == ESP_OK) fake.speed.done = false;
    return fake.speed_start_err;
}

void fc_card_speed_result(FcCardSpeed* out) { *out = fake.speed; }

void fc_net_status(FcNetStatus* out) { *out = fake.net; }

esp_err_t fc_net_scan_start(void) {
    fake.scan_starts++;
    if (fake.scan_err == ESP_OK) fake.net.activity = FcNetScanning;
    return fake.scan_err;
}

static int saved_index(const char* ssid) {
    for (int i = 0; i < fake.saved_n; i++) {
        if (strcmp(fake.saved[i], ssid) == 0) return i;
    }
    return -1;
}

void fake_save_network(const char* ssid) {
    const int k = saved_index(ssid);
    if (k >= 0) {
        memmove(&fake.saved[k], &fake.saved[k + 1], (size_t)(fake.saved_n - k - 1) * sizeof fake.saved[0]);
        fake.saved_n--;
    }
    if (fake.saved_n >= FC_NET_SAVED_MAX) fake.saved_n = FC_NET_SAVED_MAX - 1;
    memmove(&fake.saved[1], &fake.saved[0], (size_t)fake.saved_n * sizeof fake.saved[0]);
    snprintf(fake.saved[0], sizeof fake.saved[0], "%s", ssid);
    fake.saved_n++;
    fake.net.configured = true;
    if (!fake.net.connected) snprintf(fake.net.ssid, sizeof fake.net.ssid, "%s", fake.saved[0]);
}

int fc_net_scan_results(FcNetAp* out, int max) {
    const int n = fake.ap_count < max ? fake.ap_count : max;
    memcpy(out, fake.aps, (size_t)n * sizeof *out);
    for (int i = 0; i < n; i++) out[i].saved = saved_index(out[i].ssid) >= 0;   // as the service does
    return n;
}

int fc_net_saved_list(char ssids[][FC_NET_SSID_MAX + 1], int max) {
    int n = 0;
    for (int i = 0; i < fake.saved_n && n < max; i++) snprintf(ssids[n++], FC_NET_SSID_MAX + 1, "%s", fake.saved[i]);
    return n;
}

esp_err_t fc_net_connect_saved(const char* ssid) {
    if (saved_index(ssid) < 0) return ESP_ERR_NOT_FOUND;
    fake.connect_saved_calls++;
    snprintf(fake.connect_ssid, sizeof fake.connect_ssid, "%s", ssid);
    if (fake.connect_err == ESP_OK) fake.net.activity = FcNetConnecting;
    return fake.connect_err;
}

esp_err_t fc_net_forget_ssid(const char* ssid) {
    const int k = saved_index(ssid);
    if (k < 0) return ESP_ERR_NOT_FOUND;
    fake.forget_calls++;
    snprintf(fake.forgot_ssid, sizeof fake.forgot_ssid, "%s", ssid);
    memmove(&fake.saved[k], &fake.saved[k + 1], (size_t)(fake.saved_n - k - 1) * sizeof fake.saved[0]);
    fake.saved_n--;
    if (strcmp(fake.net.ssid, ssid) == 0) fake.net.connected = false;
    fake.net.configured = fake.saved_n > 0;
    if (!fake.net.connected) snprintf(fake.net.ssid, sizeof fake.net.ssid, "%s", fake.saved_n > 0 ? fake.saved[0] : "");
    return ESP_OK;
}

void fc_sound_preview(FcTune tune, bool shutdown_variant) {
    fake.previews++;
    fake.preview_tune = (int)tune;
    fake.preview_shutdown = shutdown_variant;
}

// M3.4 cue hooks in the desktop (desktop_menu.c: launch failure). Silent on the host.
void fc_sound_cue(FcSoundCue cue) { (void)cue; }

esp_err_t fc_net_connect_start(const char* ssid, const char* password) {
    fake.connect_calls++;
    snprintf(fake.connect_ssid, sizeof fake.connect_ssid, "%s", ssid);
    snprintf(fake.connect_pass, sizeof fake.connect_pass, "%s", password);
    if (fake.connect_err == ESP_OK) fake.net.activity = FcNetConnecting;
    return fake.connect_err;
}

esp_err_t fc_net_reconnect_start(void) {
    fake.reconnect_calls++;
    if (fake.connect_err == ESP_OK) fake.net.activity = FcNetConnecting;
    return fake.connect_err;
}

esp_err_t fc_net_disconnect(void) {
    fake.disconnect_calls++;
    fake.net.connected = false;
    fake.net.activity = FcNetIdle;
    return ESP_OK;
}

esp_err_t fc_net_sync_start(void) {
    if (!fake.net.connected) return ESP_ERR_INVALID_STATE;
    fake.sync_calls++;
    if (fake.sync_err == ESP_OK) fake.net.activity = FcNetSyncing;
    return fake.sync_err;
}

esp_err_t fc_net_forget(void) {
    fake.forget_calls++;
    fake.net.configured = false;
    fake.net.connected = false;
    fake.net.ssid[0] = '\0';
    return ESP_OK;
}

uint32_t fc_lock_timeout_get(void) { return fake.lock_timeout_sec; }

esp_err_t fc_lock_timeout_set(uint32_t seconds) {
    fake.lock_timeout_sets++;
    fake.lock_timeout_sec = seconds;
    return fake.setting_err;
}

uint32_t fc_setting_get(FcSettingId id) {
    if (id == FcSettingLockTimeoutSec) return fake.lock_timeout_sec;
    return (unsigned)id < FcSettingCount ? fake.settings[id] : 0u;
}

static const uint32_t k_choice_lock[] = { 30u, 60u, 180u, 300u, 600u, 0u };
static const uint32_t k_choice_tier[] = { FcSleepTierLight, FcSleepTierSoft, FcSleepTierOff };
static const uint32_t k_choice_bool[] = { 1u, 0u };
static const uint32_t k_choice_off_on[] = { 0u, 1u };
static const uint32_t k_choice_off[] = { 0u, 30u, 60u, 120u, 240u };
static const uint32_t k_choice_tune[] = { FcTuneOriginal, FcTuneOdeToJoy, FcTuneFurElise, FcTuneGrandeValse,
                                          FcTuneNone };

static const uint32_t k_choice_sleep_after[] = { 0u, 60u, 300u, 600u, 1800u };
static const uint32_t k_choice_page[] = { 0u, 1u, 2u };
static const uint32_t k_choice_clear[] = { 7u, 14u, 30u, 0u };

static int choices(FcSettingId id, const uint32_t** out) {
    switch (id) {
    case FcSettingSleepAfterSec: *out = k_choice_sleep_after; return 5;
    case FcSettingLockTimeoutSec: *out = k_choice_lock; return 6;
    case FcSettingSleepTier: *out = k_choice_tier; return 3;
    case FcSettingAutoOffMin: *out = k_choice_off; return 5;
    case FcSettingPickupWake:
    case FcSettingWifiAuto:
    case FcSettingTimeAutoSync:
    case FcSettingSound: *out = k_choice_bool; return 2;
    case FcSettingKeyClick:
    case FcSettingLink: *out = k_choice_off_on; return 2;
    case FcSettingBootTune:
    case FcSettingShutdownTune: *out = k_choice_tune; return 5;
    case FcSettingPageStyle: *out = k_choice_page; return 3;
    case FcSettingClearEvery: *out = k_choice_clear; return 4;
    default: *out = NULL; return 0;
    }
}

int fc_setting_choices(FcSettingId id, uint32_t* out, int max) {
    const uint32_t* list;
    const int n = choices(id, &list);
    for (int i = 0; i < n && out != NULL && i < max; i++) out[i] = list[i];
    return n;
}

esp_err_t fc_setting_set(FcSettingId id, uint32_t value) {
    const uint32_t* list;
    const int n = choices(id, &list);
    bool ok = false;
    for (int i = 0; i < n; i++) ok = ok || list[i] == value;
    if (!ok) return ESP_ERR_INVALID_ARG;
    fake.setting_sets++;
    if (id == FcSettingLockTimeoutSec) {
        fake.lock_timeout_sec = value;
    } else {
        fake.settings[id] = value;
    }
    return fake.setting_err;
}

esp_err_t fc_time_set_local(uint32_t local_unix) {
    fake.time_sets++;
    fake.time_set_value = local_unix;
    if (fake.time_err == ESP_OK) {
        fake.status.time_valid = true;
        fake.status.unix_sec = local_unix;
    }
    return fake.time_err;
}

/* ---- fc_log ---- */

void fc_log_write(FcLogLevel level, const char* tag, const char* format, ...) {
    (void)level; (void)tag; (void)format;
}
