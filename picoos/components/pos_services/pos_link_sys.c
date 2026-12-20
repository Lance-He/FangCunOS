/*
 * PicoLink system side (M4, contract include_sys/pos_link_sys.h): the device
 * prompts shown by the desktop, the scheduled restart and small lookups. Screen
 * mirror: pos_gui.c; remote input: pos_input.c; holds: pos_power.c; log ring:
 * pos_logring.c; OTA: pos_ota.c.
 *
 * The pairing code is never logged (it is as good as the token it buys).
 */
#include <string.h>

#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pos_hal_display.h"
#include "pos_hal_storage.h"
#include "pos_link_logic.h"
#include "pos_mutex.h"
#include "pos_svc_internal.h"
#include "pos_svc_util.h"

static const char* TAG = POS_SVC_TAG;

// A prompt nobody closes (the link side died) goes away by itself.
#define PROMPT_MAX_MS (180u * 1000u)
#define RESTART_APP_WAIT_MS 3000u

static PosMutex* s_lock;
static PosPromptState s_prompt;

static volatile bool s_restart_pending;
static volatile uint32_t s_restart_at_ms;
static const char* volatile s_restart_why;

void pos_link_sys_init(void) {
    if (s_lock != NULL) return;
    s_lock = pos_mutex_alloc();
    pos_prompt_init(&s_prompt);
}

static void lock(void) { (void)pos_mutex_acquire(s_lock, POS_FOREVER); }
static void unlock(void) { (void)pos_mutex_release(s_lock); }

/* ---- Prompts ---- */

esp_err_t pos_link_prompt_show(const PosLinkPrompt* prompt) {
    if (s_lock == NULL) return ESP_ERR_INVALID_STATE;
    // The desktop must be in front: no app, no lock page, no update page.
    const bool can_show = !pos_loader_running() && !pos_power_is_locked() && !pos_ota_active() &&
                          pos_gui_owner() == PosGuiDesktop;
    lock();
    const esp_err_t err = pos_prompt_show(&s_prompt, prompt, can_show, pos_svc_millis());
    unlock();
    if (err != ESP_OK) return err;
    pos_evlog("link prompt open kind=%d id=%u", (int)prompt->kind, (unsigned)prompt->id);
    pos_desktop_post_sys(PosSysEventLink);
    return ESP_OK;
}

PosLinkAnswer pos_link_prompt_answer(uint32_t id) {
    if (s_lock == NULL) return PosLinkAnswerGone;
    lock();
    const PosLinkAnswer a = pos_prompt_answer(&s_prompt, id);
    unlock();
    return a;
}

void pos_link_prompt_close(uint32_t id) {
    if (s_lock == NULL) return;
    lock();
    const bool closed = pos_prompt_close(&s_prompt, id, PosLinkAnswerGone);
    unlock();
    if (!closed) return;
    pos_evlog("link prompt closed id=%u by=link", (unsigned)id);
    pos_desktop_post_sys(PosSysEventLink);
}

bool pos_link_prompt_current(PosLinkPrompt* out) {
    if (s_lock == NULL) return false;
    lock();
    const bool shown = pos_prompt_current(&s_prompt, out);
    unlock();
    return shown;
}

bool pos_link_prompt_showing(void) {
    PosLinkPrompt p;
    return pos_link_prompt_current(&p);
}

void pos_link_prompt_reply(uint32_t id, PosLinkAnswer answer) {
    if (s_lock == NULL) return;
    lock();
    const bool closed = pos_prompt_close(&s_prompt, id, answer);
    const PosLinkAnswer recorded = pos_prompt_answer(&s_prompt, id);
    unlock();
    if (closed) pos_evlog("link prompt answered id=%u answer=%d", (unsigned)id, (int)recorded);
}

void pos_link_prompt_system_close(const char* why) {
    if (s_lock == NULL) return;
    lock();
    const bool closed = pos_prompt_close_any(&s_prompt);
    unlock();
    if (!closed) return;
    pos_evlog("link prompt closed by=%s", why != NULL ? why : "?");
    pos_desktop_post_sys(PosSysEventLink);
}

/* ---- Restart ---- */

void pos_sys_schedule_restart(uint32_t delay_ms, const char* why) {
    s_restart_why = why;
    s_restart_at_ms = pos_svc_millis() + delay_ms;
    s_restart_pending = true;
}

esp_err_t pos_sys_reboot(uint32_t delay_ms) {
    if (pos_ota_active()) return ESP_ERR_INVALID_STATE;
    pos_sys_schedule_restart(delay_ms, "link");
    return ESP_OK;
}

// As the loader's restart after a hung app: the app is asked to close, Wi-Fi goes
// off, the card is unmounted (event log landed), the panel rails come down.
static void __attribute__((noreturn)) restart_now(const char* why) {
    pos_evlog("restart by=%s", why != NULL ? why : "?");
    (void)pos_loader_exit_and_wait("restart", RESTART_APP_WAIT_MS);
    pos_net_stop(2000);
    pos_card_speed_stop(1000);
    (void)pos_hal_display_rails_off();
    (void)pos_hal_storage_unmount();
    esp_restart();
}

void pos_link_sys_poll(uint32_t now_ms) {
    if (s_lock != NULL) {
        lock();
        const bool expired = pos_prompt_expire(&s_prompt, now_ms, PROMPT_MAX_MS);
        unlock();
        if (expired) {
            pos_evlog("link prompt closed by=timeout");
            pos_desktop_post_sys(PosSysEventLink);
        }
    }
    if (s_restart_pending && (int32_t)(now_ms - s_restart_at_ms) >= 0) restart_now(s_restart_why);
}

/* ---- Lookups ---- */

bool pos_apps_validate_dir(const char* apps_root, const char* dir, bool* runnable, char* reason,
                           size_t reason_size) {
    if (runnable != NULL) *runnable = false;
    if (reason != NULL && reason_size > 0) reason[0] = '\0';
    if (apps_root == NULL || dir == NULL || dir[0] == '\0' || dir[0] == '.' || strchr(dir, '/') != NULL) {
        if (reason != NULL && reason_size > 0) pos_utf8_copy(reason, reason_size, POS_APPS_REASON_NO_MANIFEST);
        return false;
    }
    // ~400 bytes: not on the caller's (link) stack.
    PosAppRecord* rec = pos_svc_psram_alloc(sizeof(PosAppRecord));
    if (rec == NULL) {
        ESP_LOGW(TAG, "M4: validate %s: out of memory", dir);
        return false;
    }
    const PosAppsEnv env = {
        .api_major = POS_API_VERSION_MAJOR,
        .api_minor = POS_API_VERSION_MINOR,
        .has_glyphs = pos_text_has_glyphs,
    };
    pos_apps_scan_one(apps_root, dir, &env, rec);
    const bool valid = !rec->manifest_bad;
    if (runnable != NULL) *runnable = rec->runnable;
    if (reason != NULL && reason_size > 0) pos_utf8_copy(reason, reason_size, rec->runnable ? "" : rec->reason);
    pos_svc_psram_free(rec);
    return valid;
}
