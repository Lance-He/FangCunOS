/*
 * pos_link: watcher / system task, paired-host store, discovery, status
 * (docs/03_design/M4_PicoLink_设计.md §4.1, protocol §2, §3.2).
 *
 * The watcher runs every 100 ms:
 *   - a queued system job (link_sys_call) if any;
 *   - the discovery socket (non-blocking): "PICOLINK?" -> the /hello JSON,
 *     at most 5 replies per second;
 *   - every 500 ms: PosSettingLink + Wi-Fi -> start / stop the server; pairing
 *     prompt answers and time-outs; OTA idle time-out; staging clean-up;
 *     release PosPowerHoldLink 20 s after the last authorised request; save the
 *     hosts' "last used" stamps.
 * Tokens and pairing codes are never logged.
 */
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_memory_utils.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "nvs.h"
#include "pos_link_internal.h"
#include "pos_link_sys.h"
#include "pos_services.h"

static const char* TAG = POS_LINK_TAG;

#define WATCH_STACK 5120
#define WATCH_SLICE_MS 100u
#define TICK_MS 500u
#define DISC_MAX_PER_S 5u

PosLinkState* g_link;
static TaskHandle_t s_watch;

typedef struct {
    PosLinkSysFn fn;
    void* arg;
    esp_err_t result;
    TaskHandle_t caller;
} PosLinkJob;

/* ---- small helpers ---- */

uint32_t link_now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

void link_lock(void) { xSemaphoreTake(g_link->mu, portMAX_DELAY); }
void link_unlock(void) { xSemaphoreGive(g_link->mu); }

void* link_psram_realloc(void* p, size_t n) {
    if (n == 0) {
        heap_caps_free(p);
        return NULL;
    }
    return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void* link_psram_alloc(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

uint32_t link_next_prompt_id(void) {
    link_lock();
    if (++g_link->prompt_seq == 0) g_link->prompt_seq = 1;
    const uint32_t id = g_link->prompt_seq;
    link_unlock();
    return id;
}

esp_err_t link_sys_call(PosLinkSysFn fn, void* arg) {
    if (fn == NULL) return ESP_ERR_INVALID_ARG;
    if (esp_task_stack_is_sane_cache_disabled()) return fn(arg);  // internal stack: run here
    if (g_link == NULL || g_link->sys_q == NULL) return ESP_ERR_INVALID_STATE;
    PosLinkJob job = { fn, arg, ESP_FAIL, xTaskGetCurrentTaskHandle() };
    PosLinkJob* p = &job;
    (void)ulTaskNotifyTake(pdTRUE, 0);  // drop a stale notification
    if (xQueueSend(g_link->sys_q, &p, portMAX_DELAY) != pdTRUE) return ESP_FAIL;
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    return job.result;
}

static void run_jobs(uint32_t wait_ms) {
    PosLinkJob* job = NULL;
    TickType_t wait = pdMS_TO_TICKS(wait_ms);
    while (xQueueReceive(g_link->sys_q, &job, wait) == pdTRUE) {
        job->result = job->fn(job->arg);
        xTaskNotifyGive(job->caller);
        wait = 0;
    }
}

/* ---- paired hosts in NVS (system task only) ---- */

static void hosts_load(void) {
    PosLinkHosts t;
    pos_link_hosts_clear(&t);
    nvs_handle_t h;
    esp_err_t err = nvs_open(POS_LINK_NVS_NS, NVS_READONLY, &h);
    if (err == ESP_OK) {
        uint8_t blob[POS_LINK_HOSTS_BLOB_BYTES];
        size_t len = sizeof(blob);
        err = nvs_get_blob(h, POS_LINK_NVS_KEY_HOSTS, blob, &len);
        nvs_close(h);
        if (err == ESP_OK && !pos_link_hosts_unpack(&t, blob, len)) {
            ESP_LOGW(TAG, "link: hosts record unreadable, ignored");
        }
    }
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) ESP_LOGW(TAG, "link: hosts load %s", esp_err_to_name(err));
    link_lock();
    g_link->hosts = t;
    g_link->hosts_seen = 0;
    g_link->hosts_dirty = false;
    link_unlock();
    ESP_LOGI(TAG, "link: %d paired computer(s)", pos_link_hosts_count(&t));
}

static esp_err_t hosts_save_job(void* arg) {
    (void)arg;
    uint8_t blob[POS_LINK_HOSTS_BLOB_BYTES];
    link_lock();
    pos_link_hosts_pack(&g_link->hosts, blob);
    g_link->hosts_dirty = false;
    link_unlock();
    nvs_handle_t h;
    esp_err_t err = nvs_open(POS_LINK_NVS_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, POS_LINK_NVS_KEY_HOSTS, blob, sizeof(blob));
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "link: hosts save %s", esp_err_to_name(err));
    return err;
}

esp_err_t link_hosts_save(void) { return link_sys_call(hosts_save_job, NULL); }

/* ---- identity and discovery ---- */

static void identity_load(void) {
    char os_version[32];
    snprintf(os_version, sizeof(os_version), "%s", esp_app_get_description()->version);
    char build[9] = "";
    if (esp_app_get_elf_sha256(build, sizeof(build)) == 0) build[0] = '\0';
    uint8_t mac[6] = { 0 };
    (void)esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char device_id[13], name[10];
    pos_link_device_ids(mac, device_id, name);

    PosLinkJson j;
    pos_link_json_init(&j, link_psram_realloc);
    const PosLinkHello hello = { os_version, build, device_id, name, POS_LINK_MODEL, POS_LINK_HTTP_PORT };
    pos_link_json_hello(&j, &hello, false, false);

    link_lock();
    memcpy(g_link->os_version, os_version, sizeof(os_version));
    memcpy(g_link->build, build, sizeof(build));
    memcpy(g_link->device_id, device_id, sizeof(device_id));
    memcpy(g_link->name, name, sizeof(name));
    heap_caps_free(g_link->hello_udp);
    g_link->hello_udp = NULL;
    g_link->hello_udp_len = 0;
    if (pos_link_json_text(&j) != NULL) {
        g_link->hello_udp = j.p;  // keep the buffer
        g_link->hello_udp_len = j.len;
        j.p = NULL;
    }
    link_unlock();
    pos_link_json_free(&j);
}

static void disc_open(void) {
    const int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) {
        ESP_LOGW(TAG, "link: discovery socket failed");
        return;
    }
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(POS_LINK_DISCOVERY_PORT);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    const int flags = fcntl(s, F_GETFL, 0);
    if (bind(s, (struct sockaddr*)&a, sizeof(a)) != 0 || fcntl(s, F_SETFL, flags | O_NONBLOCK) != 0) {
        ESP_LOGW(TAG, "link: discovery bind failed");
        close(s);
        return;
    }
    g_link->udp = s;
}

static void disc_close(void) {
    if (g_link->udp >= 0) close(g_link->udp);
    g_link->udp = -1;
}

static void disc_poll(void) {
    if (g_link->udp < 0) return;
    for (int i = 0; i < 8; i++) {
        char buf[16];
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        const int n = recvfrom(g_link->udp, buf, sizeof(buf), 0, (struct sockaddr*)&from, &from_len);
        if (n < 0) return;  // EWOULDBLOCK: nothing more
        if (n != 9 || memcmp(buf, "PICOLINK?", 9) != 0) continue;
        if (!pos_link_rate_allow(&g_link->disc_rate, link_now_ms(), DISC_MAX_PER_S, 1000u)) continue;
        link_lock();
        if (g_link->hello_udp != NULL) {
            (void)sendto(g_link->udp, g_link->hello_udp, g_link->hello_udp_len, 0, (struct sockaddr*)&from,
                         from_len);
        }
        link_unlock();
    }
}

/* ---- start / stop ---- */

static bool sta_ip(char ip[16]) {
    ip[0] = '\0';
    esp_netif_t* nif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info;
    if (nif == NULL || esp_netif_get_ip_info(nif, &info) != ESP_OK || info.ip.addr == 0) return false;
    snprintf(ip, 16, IPSTR, IP2STR(&info.ip));
    return true;
}

static void server_start(const char* ip) {
    const size_t before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    identity_load();
    link_apps_recover();
    if (g_link->frame == NULL) g_link->frame = link_psram_alloc(POS_LINK_SCREEN_BYTES);
    link_lock();
    g_link->stopping = false;
    g_link->accepting = true;
    link_unlock();
    const esp_err_t err = g_link->frame != NULL ? link_http_start() : ESP_ERR_NO_MEM;
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "link: server start failed: %s", esp_err_to_name(err));
        link_lock();
        g_link->accepting = false;
        link_unlock();
        return;
    }
    disc_open();
    link_lock();
    g_link->running = true;
    snprintf(g_link->ip, sizeof(g_link->ip), "%s", ip);
    link_unlock();
    ESP_LOGI(TAG, "link: server on %s:%d internal_free=%u (start used %d)", ip, POS_LINK_HTTP_PORT,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (int)before - (int)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

static void hold_release(void) {
    link_lock();
    const bool held = g_link->hold;
    g_link->hold = false;
    link_unlock();
    if (held) pos_power_release(PosPowerHoldLink);
}

static void server_stop(void) {
    link_lock();
    g_link->accepting = false;
    g_link->stopping = true;
    link_unlock();
    disc_close();
    // Let every request finish (long waits are sliced and check `stopping`);
    // keep serving system jobs meanwhile, they may be waiting on us.
    for (int i = 0;; i++) {
        link_lock();
        const int busy = g_link->inflight;
        link_unlock();
        if (busy == 0) break;
        if (i % 50 == 49) ESP_LOGW(TAG, "link: waiting for %d request(s) to end", busy);
        run_jobs(WATCH_SLICE_MS);
    }
    link_http_stop();
    // Sessions do not outlive the server.
    link_lock();
    const PosLinkOtaState ota = g_link->ota.state;
    g_link->ota.state = PosLinkOtaIdle;
    const bool pairing = g_link->pair.active;
    const uint32_t prompt = g_link->pair.prompt_id;
    pos_link_pair_end(&g_link->pair);
    g_link->running = false;
    g_link->stopping = false;
    g_link->ip[0] = '\0';
    link_unlock();
    if (ota != PosLinkOtaIdle && ota != PosLinkOtaPrompt) pos_ota_abort();
    if (pairing) pos_link_prompt_close(prompt);
    hold_release();
    if (g_link->hosts_dirty) (void)hosts_save_job(NULL);
    heap_caps_free(g_link->frame);
    g_link->frame = NULL;
    ESP_LOGI(TAG, "link: server off");
}

/* ---- periodic work ---- */

static void tick_pairing(uint32_t now) {
    link_lock();
    PosLinkPair* p = &g_link->pair;
    bool close = false;
    uint32_t prompt = p->prompt_id;
    if (p->active) {
        const PosLinkAnswer a = pos_link_prompt_answer(p->prompt_id);
        if (a == PosLinkAnswerCancel || a == PosLinkAnswerGone || pos_link_pair_timed_out(p, now)) {
            close = a == PosLinkAnswerPending;
            pos_link_pair_end(p);
            ESP_LOGI(TAG, "link: pairing ended (%s)", a == PosLinkAnswerPending ? "timeout" : "closed on device");
        }
    }
    link_unlock();
    if (close) pos_link_prompt_close(prompt);
}

static void tick_hold(uint32_t now) {
    link_lock();
    const bool release = g_link->hold && (uint32_t)(now - g_link->last_auth_ms) >= POS_LINK_HOLD_MS;
    link_unlock();
    if (release) hold_release();
}

static void tick(uint32_t now) {
    const bool want_enabled = pos_setting_get(PosSettingLink) != 0;
    PosNetStatus net;
    pos_net_status(&net);
    char ip[16];
    const bool online = net.connected && sta_ip(ip);
    link_lock();
    g_link->enabled = want_enabled;
    const bool running = g_link->running;
    link_unlock();

    if (want_enabled && online && !running) server_start(ip);
    if (running && (!want_enabled || !online)) server_stop();
    if (!g_link->running) return;

    tick_pairing(now);
    tick_hold(now);
    link_http_tick(now);
    link_apps_tick(now);
    if (g_link->hosts_dirty) (void)hosts_save_job(NULL);
}

static void watch_task(void* arg) {
    (void)arg;
    hosts_load();
    link_http_workers_start();
    uint32_t last_tick = link_now_ms() - TICK_MS;
    for (;;) {
        run_jobs(WATCH_SLICE_MS);
        disc_poll();
        const uint32_t now = link_now_ms();
        if ((uint32_t)(now - last_tick) >= TICK_MS) {
            last_tick = now;
            tick(now);
        }
    }
}

/* ---- public ---- */

esp_err_t pos_link_init(void) {
    if (g_link != NULL) return ESP_OK;
    PosLinkState* L = heap_caps_calloc(1, sizeof(PosLinkState), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (L == NULL) return ESP_ERR_NO_MEM;
    L->udp = -1;
    L->idle_workers = 0;
    L->mu = xSemaphoreCreateMutex();
    L->frame_mu = xSemaphoreCreateMutex();
    L->sys_q = xQueueCreate(POS_LINK_WORKERS, sizeof(PosLinkJob*));
    L->work_q = xQueueCreate(POS_LINK_WORKERS, sizeof(httpd_req_t*));
    if (L->mu == NULL || L->frame_mu == NULL || L->sys_q == NULL || L->work_q == NULL) {
        ESP_LOGE(TAG, "link: init out of memory");
        return ESP_ERR_NO_MEM;  // the few bytes already taken are kept; nothing runs
    }
    g_link = L;
    // Internal-RAM stack on purpose: this task runs the flash jobs (see pos_link_internal.h).
    if (xTaskCreatePinnedToCore(watch_task, "pos_link", WATCH_STACK, NULL, 4, &s_watch, tskNO_AFFINITY) != pdPASS) {
        ESP_LOGE(TAG, "link: watcher not started");
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "link: init");
    return ESP_OK;
}

void pos_link_status(PosLinkStatus* out) {
    if (out == NULL) return;
    memset(out, 0, sizeof(*out));
    out->port = POS_LINK_HTTP_PORT;
    if (g_link == NULL) {
        out->enabled = pos_setting_get(PosSettingLink) != 0;
        return;
    }
    link_lock();
    out->enabled = g_link->enabled;
    out->running = g_link->running;
    memcpy(out->ip, g_link->ip, sizeof(out->ip));
    out->paired_hosts = (uint8_t)pos_link_hosts_count(&g_link->hosts);
    out->client_active = g_link->hold;
    link_unlock();
}

esp_err_t pos_link_unpair_all(void) {
    if (g_link == NULL) return ESP_ERR_INVALID_STATE;
    link_lock();
    pos_link_hosts_clear(&g_link->hosts);
    g_link->hosts_seen = 0;
    g_link->hosts_dirty = true;
    link_unlock();
    ESP_LOGI(TAG, "link: all computers unpaired");
    return link_hosts_save();
}
