/*
 * Settings service (M3 spec §2): one u32 per setting in NVS namespace "picoos_cfg".
 *
 * Written by the acceptance side. NVS is never erased here; nvs_flash_init() is
 * done by pos_net_init(), which runs first. Values are cached in RAM so
 * pos_setting_get() is cheap and safe from any thread.
 */
#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "pos_settings_logic.h"
#include "pos_svc_internal.h"

static const char* TAG = POS_SVC_TAG;

#define CFG_NVS_NAMESPACE "picoos_cfg"

static uint32_t s_values[PosSettingCount];
static bool s_loaded;

void pos_settings_init(void) {
    for (int i = 0; i < (int)PosSettingCount; i++) s_values[i] = pos_setting_def((PosSettingId)i)->def;
    nvs_handle_t h;
    if (nvs_open(CFG_NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        for (int i = 0; i < (int)PosSettingCount; i++) {
            uint32_t v = 0;
            if (nvs_get_u32(h, pos_setting_def((PosSettingId)i)->nvs_key, &v) == ESP_OK &&
                pos_setting_value_ok((PosSettingId)i, v)) {
                s_values[i] = v;
            }
        }
        nvs_close(h);
    }
    __atomic_store_n(&s_loaded, true, __ATOMIC_RELEASE);
}

uint32_t pos_setting_get(PosSettingId id) {
    const PosSettingDef* d = pos_setting_def(id);
    if (d == NULL) return 0;
    if (!__atomic_load_n(&s_loaded, __ATOMIC_ACQUIRE)) return d->def;
    return __atomic_load_n(&s_values[id], __ATOMIC_RELAXED);
}

esp_err_t pos_setting_set(PosSettingId id, uint32_t value) {
    if (!pos_setting_value_ok(id, value)) return ESP_ERR_INVALID_ARG;
    const PosSettingDef* d = pos_setting_def(id);
    const uint32_t old = pos_setting_get(id);
    __atomic_store_n(&s_values[id], value, __ATOMIC_RELAXED);
    nvs_handle_t h;
    esp_err_t err = nvs_open(CFG_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_u32(h, d->nvs_key, value);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "M3: setting %s nvs save: %s", d->nvs_key, esp_err_to_name(err));
    if (old != value) {
        pos_evlog("setting %s=%u", d->nvs_key, (unsigned)value);
        pos_desktop_post_sys(PosSysEventSettings);
    }
    return err;
}

int pos_setting_choices(PosSettingId id, uint32_t* out, int max) {
    const PosSettingDef* d = pos_setting_def(id);
    if (d == NULL) return 0;
    for (int i = 0; i < d->allowed_count && out != NULL && i < max; i++) out[i] = d->allowed[i];
    return d->allowed_count;
}

uint32_t pos_lock_timeout_get(void) { return pos_setting_get(PosSettingLockTimeoutSec); }

esp_err_t pos_lock_timeout_set(uint32_t seconds) { return pos_setting_set(PosSettingLockTimeoutSec, seconds); }
