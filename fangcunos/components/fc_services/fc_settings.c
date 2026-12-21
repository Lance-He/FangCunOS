/*
 * Settings service (M3 spec §2): one u32 per setting in NVS namespace "fangcun_cfg".
 *
 * Written by the acceptance side. NVS is never erased here; nvs_flash_init() is
 * done by fc_net_init(), which runs first. Values are cached in RAM so
 * fc_setting_get() is cheap and safe from any thread.
 */
#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "fc_hal_display.h"
#include "fc_settings_logic.h"
#include "fc_svc_internal.h"

static const char* TAG = FC_SVC_TAG;

#define CFG_NVS_NAMESPACE "fangcun_cfg"

static uint32_t s_values[FcSettingCount];
static bool s_loaded;

// 0.6.5: settings that the HAL reads directly; applied at boot and on every change.
static void apply(FcSettingId id, uint32_t value) {
    switch (id) {
    case FcSettingPageStyle: fc_hal_display_set_page_style((FcHalPageStyle)value); break;
    case FcSettingClearEvery: fc_hal_display_set_gc16_every((int)value); break;
    default: break;
    }
}

void fc_settings_init(void) {
    for (int i = 0; i < (int)FcSettingCount; i++) s_values[i] = fc_setting_def((FcSettingId)i)->def;
    nvs_handle_t h;
    if (nvs_open(CFG_NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        for (int i = 0; i < (int)FcSettingCount; i++) {
            uint32_t v = 0;
            if (nvs_get_u32(h, fc_setting_def((FcSettingId)i)->nvs_key, &v) == ESP_OK &&
                fc_setting_value_ok((FcSettingId)i, v)) {
                s_values[i] = v;
            }
        }
        nvs_close(h);
    }
    __atomic_store_n(&s_loaded, true, __ATOMIC_RELEASE);
    for (int i = 0; i < (int)FcSettingCount; i++) apply((FcSettingId)i, s_values[i]);
}

uint32_t fc_setting_get(FcSettingId id) {
    const FcSettingDef* d = fc_setting_def(id);
    if (d == NULL) return 0;
    if (!__atomic_load_n(&s_loaded, __ATOMIC_ACQUIRE)) return d->def;
    return __atomic_load_n(&s_values[id], __ATOMIC_RELAXED);
}

esp_err_t fc_setting_set(FcSettingId id, uint32_t value) {
    if (!fc_setting_value_ok(id, value)) return ESP_ERR_INVALID_ARG;
    const FcSettingDef* d = fc_setting_def(id);
    const uint32_t old = fc_setting_get(id);
    __atomic_store_n(&s_values[id], value, __ATOMIC_RELAXED);
    apply(id, value);
    nvs_handle_t h;
    esp_err_t err = nvs_open(CFG_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_u32(h, d->nvs_key, value);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "M3: setting %s nvs save: %s", d->nvs_key, esp_err_to_name(err));
    if (old != value) {
        fc_evlog("setting %s=%u", d->nvs_key, (unsigned)value);
        fc_desktop_post_sys(FcSysEventSettings);
    }
    return err;
}

int fc_setting_choices(FcSettingId id, uint32_t* out, int max) {
    const FcSettingDef* d = fc_setting_def(id);
    if (d == NULL) return 0;
    for (int i = 0; i < d->allowed_count && out != NULL && i < max; i++) out[i] = d->allowed[i];
    return d->allowed_count;
}

uint32_t fc_lock_timeout_get(void) { return fc_setting_get(FcSettingLockTimeoutSec); }

esp_err_t fc_lock_timeout_set(uint32_t seconds) { return fc_setting_set(FcSettingLockTimeoutSec, seconds); }
