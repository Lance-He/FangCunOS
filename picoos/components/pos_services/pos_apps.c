/*
 * apps service: the list of apps on the card (M2 spec §6.4). The scan itself is
 * logic/pos_apps_scan.c; this file holds the current list and its lock.
 */
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "pos_mutex.h"
#include "pos_svc_internal.h"
#include "pos_svc_util.h"

static const char* TAG = POS_SVC_TAG;

static PosMutex* s_lock;
static PosAppRecord* s_recs;       // POS_APPS_MAX entries, PSRAM
static int s_count;
static uint32_t s_generation;

static PosAppsBadIcons s_bad_icons;  // CRC failures, kept for the whole run (M2.1 spec §3.3)

static void lock(void) { (void)pos_mutex_acquire(s_lock, POS_FOREVER); }
static void unlock(void) { (void)pos_mutex_release(s_lock); }

esp_err_t pos_apps_init(void) {
    if (s_lock != NULL) return ESP_OK;
    s_lock = pos_mutex_alloc();
    s_recs = pos_svc_psram_alloc(sizeof(PosAppRecord) * POS_APPS_MAX);
    if (s_lock == NULL || s_recs == NULL) return ESP_ERR_NO_MEM;
    memset(s_recs, 0, sizeof(PosAppRecord) * POS_APPS_MAX);
    pos_apps_bad_icons_init(&s_bad_icons);
    return ESP_OK;
}

esp_err_t pos_apps_rescan(void) {
    if (s_lock == NULL) return ESP_ERR_INVALID_STATE;
    PosAppRecord* tmp = pos_svc_psram_alloc(sizeof(PosAppRecord) * POS_APPS_MAX);
    if (tmp == NULL) return ESP_ERR_NO_MEM;
    int n = 0;
    int skipped = 0;
    if (pos_status_card_mounted()) {
        const PosAppsEnv env = {
            .api_major = POS_API_VERSION_MAJOR,
            .api_minor = POS_API_VERSION_MINOR,
            .has_glyphs = pos_text_has_glyphs,
        };
        n = pos_apps_scan_dir(POS_SVC_APPS_DIR, &env, tmp, POS_APPS_MAX, &skipped);
        if (n < 0) n = 0;  // no PicoOS/apps directory: no apps
    }
    lock();
    memcpy(s_recs, tmp, sizeof(PosAppRecord) * (size_t)n);
    s_count = n;
    s_generation++;
    unlock();
    pos_svc_psram_free(tmp);
    // The internal-RAM figures give a baseline for the Wi-Fi / speed-test lows (M2.2).
    pos_evlog("apps scanned n=%d internal_free=%u internal_min=%u", n,
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
              (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    if (skipped > 0) pos_evlog("apps ignored n=%d (more than %d)", skipped, POS_APPS_MAX);
    for (int i = 0; i < n; i++) {
        PosAppRecord r;
        if (!pos_apps_record(i, &r)) break;
        ESP_LOGI(TAG, "M2: app %d id=%s version=%s runnable=%d icon=%d", i, r.id, r.version, r.runnable ? 1 : 0,
                 r.has_icon ? 1 : 0);
    }
    return ESP_OK;
}

int pos_apps_count(void) {
    if (s_lock == NULL) return 0;
    lock();
    const int n = s_count;
    unlock();
    return n;
}

uint32_t pos_apps_generation(void) {
    if (s_lock == NULL) return 0;
    lock();
    const uint32_t g = s_generation;
    unlock();
    return g;
}

bool pos_apps_record(int index, PosAppRecord* out) {
    if (s_lock == NULL || out == NULL) return false;
    lock();
    const bool ok = index >= 0 && index < s_count;
    if (ok) *out = s_recs[index];
    unlock();
    return ok;
}

bool pos_apps_get(int index, PosAppInfo* out) {
    PosAppRecord r;
    if (out == NULL || !pos_apps_record(index, &r)) return false;
    memset(out, 0, sizeof(*out));
    _Static_assert(sizeof(out->id) == sizeof(r.id), "id size");
    _Static_assert(sizeof(out->name) == sizeof(r.name), "name size");
    _Static_assert(sizeof(out->version) == sizeof(r.version), "version size");
    _Static_assert(sizeof(out->reason) == sizeof(r.reason), "reason size");
    memcpy(out->id, r.id, sizeof(out->id));
    memcpy(out->name, r.name, sizeof(out->name));
    memcpy(out->version, r.version, sizeof(out->version));
    memcpy(out->reason, r.reason, sizeof(out->reason));
    out->runnable = r.runnable;
    lock();
    const bool bad = r.icon_check_crc && pos_apps_bad_icons_has(&s_bad_icons, r.dir, r.icon_crc32);
    unlock();
    out->has_icon = r.has_icon && !bad;
    out->crashes = pos_app_guard_crashes(r.id);   // M5
    out->disabled = pos_cg_disabled(out->crashes);
    return true;
}

// M5 (spec §4). Desktop thread (also the link's enable job, which runs there).
esp_err_t pos_apps_set_enabled(int index, bool enabled) {
    PosAppRecord r;
    if (!pos_apps_record(index, &r)) return ESP_ERR_NOT_FOUND;
    const bool changed = pos_app_guard_set(r.id, enabled ? 0 : POS_CG_LIMIT);
    if (enabled) {
        pos_evlog("app enabled %s", r.id);
    } else if (changed) {
        pos_evlog("app disabled %s crashes=%u", r.id, (unsigned)POS_CG_LIMIT);
    }
    pos_app_guard_flush();
    if (changed) {
        // The list shows the new state: same list, new generation.
        lock();
        s_generation++;
        unlock();
        pos_desktop_post_sys(PosSysEventAppsChanged);
    }
    return ESP_OK;
}

esp_err_t pos_apps_load_icon(int index, uint8_t* out, size_t out_size) {
    if (out == NULL || out_size < POS_APPS_ICON_BYTES) return ESP_ERR_INVALID_ARG;
    PosAppRecord r;
    if (!pos_apps_record(index, &r)) return ESP_ERR_NOT_FOUND;
    if (!r.has_icon) return ESP_ERR_NOT_FOUND;
    lock();
    const bool bad = r.icon_check_crc && pos_apps_bad_icons_has(&s_bad_icons, r.dir, r.icon_crc32);
    unlock();
    if (bad) return ESP_ERR_NOT_FOUND;
    if (!pos_status_card_mounted()) return ESP_ERR_INVALID_STATE;
    char path[160];
    snprintf(path, sizeof(path), "%s/%s/icon.g4", POS_SVC_APPS_DIR, r.dir);
    FILE* f = fopen(path, "rb");
    if (f == NULL) return ESP_ERR_NOT_FOUND;
    const size_t got = fread(out, 1, POS_APPS_ICON_BYTES, f);
    fclose(f);
    if (got != POS_APPS_ICON_BYTES) return ESP_FAIL;
    if (!r.icon_check_crc || r.icon_crc_ok) return ESP_OK;

    // First load of a declared icon: check its CRC once.
    const bool crc_ok = pos_crc32_update(0, out, POS_APPS_ICON_BYTES) == r.icon_crc32;
    lock();
    if (crc_ok) {
        // The list may have been rescanned meanwhile: mark only the same record.
        if (index < s_count && strcmp(s_recs[index].dir, r.dir) == 0 && s_recs[index].icon_crc32 == r.icon_crc32) {
            s_recs[index].icon_crc_ok = true;
        }
    } else {
        pos_apps_bad_icons_add(&s_bad_icons, r.dir, r.icon_crc32);
    }
    unlock();
    if (crc_ok) return ESP_OK;
    pos_evlog("icon invalid %s", r.id);
    return ESP_ERR_INVALID_CRC;
}
