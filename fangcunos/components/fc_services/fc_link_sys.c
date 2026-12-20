/*
 * FCLink system side (M4, contract include_sys/fc_link_sys.h): the device
 * prompts shown by the desktop, the scheduled restart and small lookups. Screen
 * mirror: fc_gui.c; remote input: fc_input.c; holds: fc_power.c; log ring:
 * fc_logring.c; OTA: fc_ota.c.
 *
 * The pairing code is never logged (it is as good as the token it buys).
 */
#include <string.h>

#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fc_hal_display.h"
#include "fc_hal_storage.h"
#include "fc_link_logic.h"
#include "fc_mutex.h"
#include "fc_svc_internal.h"
#include "fc_svc_util.h"

static const char* TAG = FC_SVC_TAG;

// A prompt nobody closes (the link side died) goes away by itself.
#define PROMPT_MAX_MS (180u * 1000u)
#define RESTART_APP_WAIT_MS 3000u

static FcMutex* s_lock;
static FcPromptState s_prompt;

static volatile bool s_restart_pending;
static volatile uint32_t s_restart_at_ms;
static const char* volatile s_restart_why;

void fc_link_sys_init(void) {
    if (s_lock != NULL) return;
    s_lock = fc_mutex_alloc();
    fc_prompt_init(&s_prompt);
}

static void lock(void) { (void)fc_mutex_acquire(s_lock, FC_FOREVER); }
static void unlock(void) { (void)fc_mutex_release(s_lock); }

/* ---- Prompts ---- */

esp_err_t fc_link_prompt_show(const FcLinkPrompt* prompt) {
    if (s_lock == NULL) return ESP_ERR_INVALID_STATE;
    // The desktop must be in front: no app, no lock page, no update page.
    const bool can_show = !fc_loader_running() && !fc_power_is_locked() && !fc_ota_active() &&
                          fc_gui_owner() == FcGuiDesktop;
    lock();
    const esp_err_t err = fc_prompt_show(&s_prompt, prompt, can_show, fc_svc_millis());
    unlock();
    if (err != ESP_OK) return err;
    fc_evlog("link prompt open kind=%d id=%u", (int)prompt->kind, (unsigned)prompt->id);
    fc_desktop_post_sys(FcSysEventLink);
    return ESP_OK;
}

FcLinkAnswer fc_link_prompt_answer(uint32_t id) {
    if (s_lock == NULL) return FcLinkAnswerGone;
    lock();
    const FcLinkAnswer a = fc_prompt_answer(&s_prompt, id);
    unlock();
    return a;
}

void fc_link_prompt_close(uint32_t id) {
    if (s_lock == NULL) return;
    lock();
    const bool closed = fc_prompt_close(&s_prompt, id, FcLinkAnswerGone);
    unlock();
    if (!closed) return;
    fc_evlog("link prompt closed id=%u by=link", (unsigned)id);
    fc_desktop_post_sys(FcSysEventLink);
}

bool fc_link_prompt_current(FcLinkPrompt* out) {
    if (s_lock == NULL) return false;
    lock();
    const bool shown = fc_prompt_current(&s_prompt, out);
    unlock();
    return shown;
}

bool fc_link_prompt_showing(void) {
    FcLinkPrompt p;
    return fc_link_prompt_current(&p);
}

void fc_link_prompt_reply(uint32_t id, FcLinkAnswer answer) {
    if (s_lock == NULL) return;
    lock();
    const bool closed = fc_prompt_close(&s_prompt, id, answer);
    const FcLinkAnswer recorded = fc_prompt_answer(&s_prompt, id);
    unlock();
    if (closed) fc_evlog("link prompt answered id=%u answer=%d", (unsigned)id, (int)recorded);
}

void fc_link_prompt_system_close(const char* why) {
    if (s_lock == NULL) return;
    lock();
    const bool closed = fc_prompt_close_any(&s_prompt);
    unlock();
    if (!closed) return;
    fc_evlog("link prompt closed by=%s", why != NULL ? why : "?");
    fc_desktop_post_sys(FcSysEventLink);
}

/* ---- Restart ---- */

void fc_sys_schedule_restart(uint32_t delay_ms, const char* why) {
    s_restart_why = why;
    s_restart_at_ms = fc_svc_millis() + delay_ms;
    s_restart_pending = true;
}

esp_err_t fc_sys_reboot(uint32_t delay_ms) {
    if (fc_ota_active()) return ESP_ERR_INVALID_STATE;
    fc_sys_schedule_restart(delay_ms, "link");
    return ESP_OK;
}

// As the loader's restart after a hung app: the app is asked to close, Wi-Fi goes
// off, the card is unmounted (event log landed), the panel rails come down.
static void __attribute__((noreturn)) restart_now(const char* why) {
    fc_evlog("restart by=%s", why != NULL ? why : "?");
    (void)fc_loader_exit_and_wait("restart", RESTART_APP_WAIT_MS);
    fc_net_stop(2000);
    fc_card_speed_stop(1000);
    (void)fc_hal_display_rails_off();
    (void)fc_hal_storage_unmount();
    esp_restart();
}

void fc_link_sys_poll(uint32_t now_ms) {
    if (s_lock != NULL) {
        lock();
        const bool expired = fc_prompt_expire(&s_prompt, now_ms, PROMPT_MAX_MS);
        unlock();
        if (expired) {
            fc_evlog("link prompt closed by=timeout");
            fc_desktop_post_sys(FcSysEventLink);
        }
    }
    if (s_restart_pending && (int32_t)(now_ms - s_restart_at_ms) >= 0) restart_now(s_restart_why);
}

/* ---- Lookups ---- */

bool fc_apps_validate_dir(const char* apps_root, const char* dir, bool* runnable, char* reason,
                           size_t reason_size) {
    if (runnable != NULL) *runnable = false;
    if (reason != NULL && reason_size > 0) reason[0] = '\0';
    if (apps_root == NULL || dir == NULL || dir[0] == '\0' || dir[0] == '.' || strchr(dir, '/') != NULL) {
        if (reason != NULL && reason_size > 0) fc_utf8_copy(reason, reason_size, FC_APPS_REASON_NO_MANIFEST);
        return false;
    }
    // ~400 bytes: not on the caller's (link) stack.
    FcAppRecord* rec = fc_svc_psram_alloc(sizeof(FcAppRecord));
    if (rec == NULL) {
        ESP_LOGW(TAG, "M4: validate %s: out of memory", dir);
        return false;
    }
    const FcAppsEnv env = {
        .api_major = FC_API_VERSION_MAJOR,
        .api_minor = FC_API_VERSION_MINOR,
        .has_glyphs = fc_text_has_glyphs,
    };
    fc_apps_scan_one(apps_root, dir, &env, rec);
    const bool valid = !rec->manifest_bad;
    if (runnable != NULL) *runnable = rec->runnable;
    if (reason != NULL && reason_size > 0) fc_utf8_copy(reason, reason_size, rec->runnable ? "" : rec->reason);
    fc_svc_psram_free(rec);
    return valid;
}
