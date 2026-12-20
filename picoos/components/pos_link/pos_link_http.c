/*
 * pos_link HTTP server (protocol §1, §3): dispatcher, workers, auth and the
 * routes except /apps (pos_link_apps.c).
 *
 * The httpd task only turns each request into an async copy and queues it; a
 * worker (PSRAM stack) handles it, sends the response, then closes the socket
 * (every response says "Connection: close"). Work that may touch the SPI flash
 * goes through link_sys_call (system task, internal stack).
 */
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "pos_api.h"
#include "pos_link_codec.h"
#include "pos_link_internal.h"
#include "pos_link_names.h"
#include "pos_link_sys.h"
#include "pos_services.h"

static const char* TAG = POS_LINK_TAG;

#define HTTPD_STACK 6144
#define WORKER_STACK 8192
#define WAIT_MAX_MS 15000u
#define WAIT_SLICE_MS 500u
#define LOG_LINES_MAX 200
#define RECV_RETRIES 3
#define DRAIN_MAX 65536u

#define STR2(x) #x
#define STR(x) STR2(x)

/* ---- response helpers ---- */

const char* link_status_line(int status) {
    switch (status) {
        case 200: return "200 OK";
        case 204: return "204 No Content";
        case 400: return "400 Bad Request";
        case 401: return "401 Unauthorized";
        case 403: return "403 Forbidden";
        case 404: return "404 Not Found";
        case 409: return "409 Conflict";
        case 410: return "410 Gone";
        case 413: return "413 Payload Too Large";
        case 422: return "422 Unprocessable Entity";
        case 429: return "429 Too Many Requests";
        case 503: return "503 Service Unavailable";
        default: return "500 Internal Server Error";
    }
}

static void common_headers(httpd_req_t* r, int status) {
    httpd_resp_set_status(r, link_status_line(status));
    httpd_resp_set_hdr(r, "Connection", "close");
}

esp_err_t link_send_json(httpd_req_t* r, int status, PosLinkJson* j) {
    const char* text = pos_link_json_text(j);
    if (text == NULL) {
        static const char k_oom[] = "{\"ok\":false,\"error\":\"internal\",\"message\":\"设备内存不足\"}";
        common_headers(r, 500);
        httpd_resp_set_type(r, "application/json; charset=utf-8");
        return httpd_resp_send(r, k_oom, sizeof(k_oom) - 1);
    }
    common_headers(r, status);
    httpd_resp_set_type(r, "application/json; charset=utf-8");
    return httpd_resp_send(r, text, (ssize_t)j->len);
}

esp_err_t link_send_error(httpd_req_t* r, PosLinkErr e, const char* message) {
    PosLinkJson j;
    pos_link_json_init(&j, link_psram_realloc);
    pos_link_json_error(&j, e, message);
    const esp_err_t err = link_send_json(r, pos_link_err_status(e), &j);
    pos_link_json_free(&j);
    return err;
}

esp_err_t link_send_ok(httpd_req_t* r) {
    PosLinkJson j;
    pos_link_json_init(&j, link_psram_realloc);
    pos_link_json_ok(&j);
    const esp_err_t err = link_send_json(r, 200, &j);
    pos_link_json_free(&j);
    return err;
}

static bool stopping(void) {
    link_lock();
    const bool s = g_link->stopping;
    link_unlock();
    return s;
}

int link_recv(httpd_req_t* r, char* buf, size_t len) {
    for (int tries = 0;; tries++) {
        const int n = httpd_req_recv(r, buf, len);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && tries < RECV_RETRIES && !stopping()) continue;
        return n;
    }
}

int link_read_body(httpd_req_t* r, char* buf, size_t max) {
    if (r->content_len > max) return -2;
    size_t got = 0;
    while (got < r->content_len) {
        const int n = link_recv(r, buf + got, r->content_len - got);
        if (n <= 0) return -1;
        got += (size_t)n;
    }
    buf[got] = '\0';
    return (int)got;
}

/* Read and drop a small unread body so the computer sees the response, not a reset. */
static void drain(httpd_req_t* r) {
    if (r->content_len == 0 || r->content_len > DRAIN_MAX) return;
    char tmp[256];
    size_t left = r->content_len;
    while (left > 0) {
        const int n = httpd_req_recv(r, tmp, left < sizeof(tmp) ? left : sizeof(tmp));
        if (n <= 0) return;
        left -= (size_t)n;
    }
}

bool link_card_ready(void) {
    PosSysStatus st;
    pos_sys_status(&st);
    return st.card_present && st.card_mounted;
}

static PosLinkErr ota_err(PosOtaResult r, const char** msg) {
    *msg = NULL;
    switch (r) {
        case PosOtaBusy: return PosLinkErrBusy;
        case PosOtaLocked: return PosLinkErrLocked;
        case PosOtaTooLarge: *msg = "固件超过 3 MB"; return PosLinkErrTooLarge;
        case PosOtaLowBattery: *msg = "电量不足 30%，请先充电"; return PosLinkErrInvalid;
        case PosOtaNoPartition: *msg = "没有可写的升级分区"; return PosLinkErrInternal;
        case PosOtaBadImage: *msg = "固件镜像无效"; return PosLinkErrInvalid;
        case PosOtaBadHash: *msg = "SHA-256 不一致"; return PosLinkErrInvalid;
        case PosOtaIo: *msg = "写入闪存失败"; return PosLinkErrInternal;
        default: return PosLinkErrInternal;
    }
}

/* ---- auth ---- */

/* Slot of the computer whose token the request carries, or -1. Marks activity
 * (keep-awake, LRU) when `mark` is set. */
static int auth_slot(httpd_req_t* r, bool mark) {
    char value[80];
    if (httpd_req_get_hdr_value_str(r, "Authorization", value, sizeof(value)) != ESP_OK) return -1;
    uint8_t raw[POS_LINK_TOKEN_BYTES];
    const bool ok = pos_link_bearer_parse(value, raw);
    memset(value, 0, sizeof(value));
    if (!ok) return -1;
    uint8_t hash[POS_LINK_HASH_BYTES];
    pos_link_token_hash(raw, hash);
    memset(raw, 0, sizeof(raw));
    bool take_hold = false;
    link_lock();
    const int slot = pos_link_hosts_find(&g_link->hosts, hash);
    if (slot >= 0 && mark) {
        pos_link_hosts_touch(&g_link->hosts, slot);
        if ((g_link->hosts_seen & (1u << slot)) == 0) {  // save the LRU stamp once per run
            g_link->hosts_seen |= (uint8_t)(1u << slot);
            g_link->hosts_dirty = true;
        }
        g_link->last_auth_ms = link_now_ms();
        take_hold = !g_link->hold;
        g_link->hold = true;
    }
    link_unlock();
    if (take_hold) pos_power_hold(PosPowerHoldLink);
    return slot;
}

/* ---- /hello ---- */

static esp_err_t r_hello(httpd_req_t* r) {
    // A valid token on /hello counts as activity: the PC heartbeats with it every
    // 3 s, which keeps PC connection mode on (M4, 2026-12-20).
    const bool paired = auth_slot(r, true) >= 0;
    PosLinkJson j;
    pos_link_json_init(&j, link_psram_realloc);
    link_lock();
    char os_version[32], build[9], device_id[13], name[10];
    memcpy(os_version, g_link->os_version, sizeof(os_version));
    memcpy(build, g_link->build, sizeof(build));
    memcpy(device_id, g_link->device_id, sizeof(device_id));
    memcpy(name, g_link->name, sizeof(name));
    link_unlock();
    const PosLinkHello h = { os_version, build, device_id, name, POS_LINK_MODEL, POS_LINK_HTTP_PORT };
    pos_link_json_hello(&j, &h, true, paired);
    const esp_err_t err = link_send_json(r, 200, &j);
    pos_link_json_free(&j);
    return err;
}

/* ---- pairing ---- */

static esp_err_t r_pair_request(httpd_req_t* r) {
    link_lock();
    const bool allowed =
        pos_link_rate_allow(&g_link->pair_rate, link_now_ms(), POS_LINK_PAIR_RATE_MAX, POS_LINK_PAIR_RATE_WINDOW_MS);
    link_unlock();
    if (!allowed) {
        drain(r);
        return link_send_error(r, PosLinkErrRateLimited, "配对请求太频繁，请 1 分钟后再试");
    }
    char body[POS_LINK_BODY_MAX + 1];
    char host[POS_LINK_HOST_NAME_MAX + 1];
    const int n = link_read_body(r, body, POS_LINK_BODY_MAX);
    if (n == -2) return link_send_error(r, PosLinkErrTooLarge, NULL);
    if (n < 0 || !pos_link_parse_pair_request(body, (size_t)n, host)) {
        return link_send_error(r, PosLinkErrBadRequest, "host 应为 1–32 个字符");
    }
    char app[POS_LINK_APP_DIR_BYTES];
    if (pos_loader_running_dir(app, sizeof(app))) return link_send_error(r, PosLinkErrBusy, "设备正在运行应用");
    if (pos_power_is_locked()) return link_send_error(r, PosLinkErrLocked, NULL);

    uint8_t rnd[POS_LINK_PAIR_RANDOM_BYTES];
    esp_fill_random(rnd, sizeof(rnd));
    PosLinkPrompt prompt;
    memset(&prompt, 0, sizeof(prompt));
    prompt.kind = PosLinkPromptPair;
    prompt.id = link_next_prompt_id();
    char pair_id[17];
    link_lock();
    const uint32_t now = link_now_ms();
    const bool busy = pos_link_pair_open(&g_link->pair, now);
    if (!busy) {
        pos_link_pair_begin(&g_link->pair, now, host, rnd);
        g_link->pair.prompt_id = prompt.id;
        memcpy(prompt.host, g_link->pair.host, sizeof(prompt.host));
        memcpy(prompt.code, g_link->pair.code, sizeof(prompt.code));
        memcpy(pair_id, g_link->pair.pair_id, sizeof(pair_id));
    }
    link_unlock();
    memset(rnd, 0, sizeof(rnd));
    if (busy) return link_send_error(r, PosLinkErrBusy, "另一个配对正在进行");

    const esp_err_t shown = pos_link_prompt_show(&prompt);
    memset(prompt.code, 0, sizeof(prompt.code));
    if (shown != ESP_OK) {
        link_lock();
        pos_link_pair_end(&g_link->pair);
        link_unlock();
        if (pos_power_is_locked()) return link_send_error(r, PosLinkErrLocked, NULL);
        return link_send_error(r, PosLinkErrBusy, "设备不在桌面");
    }
    ESP_LOGI(TAG, "link: pairing requested by \"%s\"", host);
    PosLinkJson j;
    pos_link_json_init(&j, link_psram_realloc);
    pos_link_json_obj_begin(&j);
    pos_link_json_key(&j, "ok");
    pos_link_json_bool(&j, true);
    pos_link_json_key(&j, "pair_id");
    pos_link_json_str(&j, pair_id);
    pos_link_json_key(&j, "expires_in");
    pos_link_json_u64(&j, POS_LINK_PAIR_TTL_MS / 1000u);
    pos_link_json_obj_end(&j);
    const esp_err_t err = link_send_json(r, 200, &j);
    pos_link_json_free(&j);
    return err;
}

static esp_err_t r_pair_confirm(httpd_req_t* r) {
    char body[POS_LINK_BODY_MAX + 1];
    char pair_id[17], code[7];
    const int n = link_read_body(r, body, POS_LINK_BODY_MAX);
    if (n == -2) return link_send_error(r, PosLinkErrTooLarge, NULL);
    if (n < 0 || !pos_link_parse_pair_confirm(body, (size_t)n, pair_id, code)) {
        memset(body, 0, sizeof(body));
        return link_send_error(r, PosLinkErrBadRequest, NULL);
    }
    memset(body, 0, sizeof(body));

    link_lock();
    PosLinkPair* p = &g_link->pair;
    const uint32_t prompt = p->prompt_id;
    char host[POS_LINK_HOST_NAME_MAX + 1];
    memcpy(host, p->host, sizeof(host));
    bool was_active = p->active;
    if (p->active) {
        const PosLinkAnswer a = pos_link_prompt_answer(prompt);
        if (a == PosLinkAnswerCancel || a == PosLinkAnswerGone) {
            pos_link_pair_end(p);
            was_active = false;  // already closed on the device
        }
    }
    const PosLinkPairResult res = pos_link_pair_confirm(p, link_now_ms(), pair_id, code);
    const bool ended = was_active && !p->active;
    link_unlock();
    memset(code, 0, sizeof(code));
    if (ended) pos_link_prompt_close(prompt);

    if (res == PosLinkPairExpired) return link_send_error(r, PosLinkErrExpired, "配对已过期，请重新发起");
    if (res == PosLinkPairWrong) {
        return link_send_error(r, PosLinkErrDeclined, ended ? "配对码错误次数过多，请重新发起" : "配对码错误");
    }

    uint8_t raw[POS_LINK_TOKEN_BYTES];
    uint8_t hash[POS_LINK_HASH_BYTES];
    esp_fill_random(raw, sizeof(raw));
    pos_link_token_hash(raw, hash);
    link_lock();
    const int slot = pos_link_hosts_add(&g_link->hosts, host, hash);
    g_link->hosts_seen |= (uint8_t)(1u << slot);
    link_unlock();
    if (link_hosts_save() != ESP_OK) {
        memset(raw, 0, sizeof(raw));
        link_lock();
        pos_link_hosts_remove(&g_link->hosts, slot);
        link_unlock();
        return link_send_error(r, PosLinkErrInternal, "无法保存配对信息");
    }
    char hex[POS_LINK_TOKEN_HEX + 1];
    pos_link_hex(raw, sizeof(raw), hex);
    memset(raw, 0, sizeof(raw));
    ESP_LOGI(TAG, "link: paired \"%s\" (slot %d)", host, slot);
    PosLinkJson j;
    pos_link_json_init(&j, link_psram_realloc);
    pos_link_json_obj_begin(&j);
    pos_link_json_key(&j, "ok");
    pos_link_json_bool(&j, true);
    pos_link_json_key(&j, "token");
    pos_link_json_str(&j, hex);
    pos_link_json_obj_end(&j);
    memset(hex, 0, sizeof(hex));
    const esp_err_t err = link_send_json(r, 200, &j);
    if (j.p != NULL) memset(j.p, 0, j.len);
    pos_link_json_free(&j);
    return err;
}

static esp_err_t r_pair_delete(httpd_req_t* r, int slot) {
    link_lock();
    pos_link_hosts_remove(&g_link->hosts, slot);
    link_unlock();
    ESP_LOGI(TAG, "link: computer in slot %d unpaired itself", slot);
    if (link_hosts_save() != ESP_OK) return link_send_error(r, PosLinkErrInternal, "无法保存配对信息");
    return link_send_ok(r);
}

/* ---- /info ---- */

typedef struct {
    PosLinkInfo in;
    char os_version[32];
    char build[9];
    char api[8];
    char idf[24];
    char ssid[33];
    char ip[16];
    char app[POS_LINK_APP_DIR_BYTES];
} InfoCtx;

static esp_err_t info_job(void* arg) {
    InfoCtx* c = (InfoCtx*)arg;
    PosLinkInfo* in = &c->in;
    PosSysInfo* si = heap_caps_calloc(1, sizeof(PosSysInfo), MALLOC_CAP_8BIT);
    if (si == NULL) return ESP_ERR_NO_MEM;
    pos_sys_info(si);
    in->uptime_s = si->uptime_sec;
    in->reset_reason = pos_link_reset_reason_name(si->reset_reason);
    in->internal_free = si->internal_free;
    in->internal_min = si->internal_min_free;
    in->psram_free = si->psram_free;
    in->psram_min = si->psram_min_free;
    heap_caps_free(si);

    in->partition = pos_ota_running_label();
    in->ota_slots = pos_ota_slot_count();
    in->rolled_back = pos_ota_rolled_back();

    PosSysStatus st;
    pos_sys_status(&st);
    in->battery_valid = st.battery_valid;
    in->battery_percent = st.battery_percent;
    in->charging = st.charging;
    in->charge_full = st.charge_full;
    in->card_present = st.card_present;
    in->card_mounted = st.card_mounted;
    in->time_valid = st.time_valid;
    in->local_unix = st.unix_sec;
    if (st.card_mounted) {
        PosCardDetail cd;
        if (pos_card_detail(&cd) == ESP_OK) {
            in->card_detail = true;
            in->card_total = cd.capacity_bytes;
            in->card_free = cd.free_bytes;
            in->apps_bytes = cd.apps_bytes;
        }
    }
    return ESP_OK;
}

static esp_err_t r_info(httpd_req_t* r) {
    InfoCtx* c = heap_caps_calloc(1, sizeof(InfoCtx), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (c == NULL) return link_send_error(r, PosLinkErrInternal, NULL);
    PosLinkInfo* in = &c->in;
    if (link_sys_call(info_job, c) != ESP_OK) {
        heap_caps_free(c);
        return link_send_error(r, PosLinkErrInternal, NULL);
    }
    snprintf(c->os_version, sizeof(c->os_version), "%s", esp_app_get_description()->version);
    in->os_version = c->os_version;
    link_lock();
    memcpy(c->build, g_link->build, sizeof(c->build));
    memcpy(c->ip, g_link->ip, sizeof(c->ip));
    link_unlock();
    in->build = c->build;
    snprintf(c->api, sizeof(c->api), "%d.%d", POS_API_VERSION_MAJOR, POS_API_VERSION_MINOR);
    in->api = c->api;
    snprintf(c->idf, sizeof(c->idf), "v%d.%d", ESP_IDF_VERSION_MAJOR, ESP_IDF_VERSION_MINOR);
    in->idf = c->idf;
    PosNetStatus net;
    pos_net_status(&net);
    if (net.connected) {
        snprintf(c->ssid, sizeof(c->ssid), "%s", net.ssid);
        in->ssid = c->ssid;
        in->rssi_valid = net.rssi != 0;
        in->rssi = net.rssi;
    }
    in->ip = c->ip[0] != '\0' ? c->ip : NULL;
    in->screen_w = POS_LINK_SCREEN_W;
    in->screen_h = POS_LINK_SCREEN_H;
    in->locked = pos_power_is_locked();
    in->app = pos_loader_running_dir(c->app, sizeof(c->app)) ? c->app : NULL;
    in->set_sound = pos_setting_get(PosSettingSound);
    in->set_key_click = pos_setting_get(PosSettingKeyClick);
    in->set_lock_sec = pos_setting_get(PosSettingLockTimeoutSec);
    in->set_link = pos_setting_get(PosSettingLink);

    PosLinkJson j;
    pos_link_json_init(&j, link_psram_realloc);
    pos_link_json_info(&j, in);
    const esp_err_t err = link_send_json(r, 200, &j);
    pos_link_json_free(&j);
    heap_caps_free(c);
    return err;
}

/* ---- /screen ---- */

static esp_err_t r_screen(httpd_req_t* r) {
    uint32_t after = 0, wait = 0;
    if (!pos_link_query_u32(r->uri, "after", 0, &after) || !pos_link_query_u32(r->uri, "wait", 0, &wait)) {
        return link_send_error(r, PosLinkErrBadRequest, NULL);
    }
    if (wait > WAIT_MAX_MS) return link_send_error(r, PosLinkErrBadRequest, "wait 超出 0..15000");
    // A frame id above the current one comes from before a restart: send the current frame.
    uint32_t cur = pos_screen_frame_id();
    const uint32_t start = link_now_ms();
    while (cur == after && !stopping()) {
        const uint32_t spent = link_now_ms() - start;
        if (spent >= wait) break;
        const uint32_t left = wait - spent;
        cur = pos_screen_wait(after, left < WAIT_SLICE_MS ? left : WAIT_SLICE_MS);
    }
    if (cur == after) {
        common_headers(r, 204);
        return httpd_resp_send(r, NULL, 0);
    }

    xSemaphoreTake(g_link->frame_mu, portMAX_DELAY);
    uint8_t* out = NULL;
    size_t total = 0;
    uint32_t id = 0;
    bool locked = false;
    char app[POS_LINK_APP_DIR_BYTES] = "";
    esp_err_t err = g_link->frame != NULL ? pos_screen_copy(g_link->frame, POS_LINK_SCREEN_BYTES, &id, &locked, app,
                                                            sizeof(app))
                                          : ESP_ERR_INVALID_STATE;
    if (err == ESP_OK) {
        const size_t n = pos_link_rle4_size(g_link->frame, POS_LINK_SCREEN_W, POS_LINK_SCREEN_H);
        out = n > 0 ? link_psram_alloc(POS_LINK_FRAME_HEADER_BYTES + n) : NULL;
        if (out != NULL) {
            const uint8_t flags = (uint8_t)((locked ? POS_LINK_FRAME_FLAG_LOCKED : 0) |
                                            (app[0] != '\0' ? POS_LINK_FRAME_FLAG_APP : 0));
            pos_link_frame_header(out, POS_LINK_SCREEN_W, POS_LINK_SCREEN_H, id, flags);
            total = POS_LINK_FRAME_HEADER_BYTES +
                    pos_link_rle4_encode(g_link->frame, POS_LINK_SCREEN_W, POS_LINK_SCREEN_H,
                                         out + POS_LINK_FRAME_HEADER_BYTES, n);
        }
    }
    xSemaphoreGive(g_link->frame_mu);
    if (out == NULL || total <= POS_LINK_FRAME_HEADER_BYTES) {
        heap_caps_free(out);
        return link_send_error(r, PosLinkErrInternal, "无法读取画面");
    }
    common_headers(r, 200);
    httpd_resp_set_type(r, "application/x-picolink-frame");
    err = httpd_resp_send(r, (const char*)out, (ssize_t)total);
    heap_caps_free(out);
    return err;
}

/* ---- /input ---- */

static esp_err_t r_input(httpd_req_t* r) {
    char body[POS_LINK_BODY_MAX + 1];
    const int n = link_read_body(r, body, POS_LINK_BODY_MAX);
    if (n == -2) return link_send_error(r, PosLinkErrTooLarge, NULL);
    PosLinkInput in;
    if (n < 0 || !pos_link_parse_input(body, (size_t)n, POS_LINK_SCREEN_W, POS_LINK_SCREEN_H, &in)) {
        return link_send_error(r, PosLinkErrBadRequest, NULL);
    }
    if (pos_power_is_locked()) return link_send_error(r, PosLinkErrLocked, "设备已锁屏，请先在设备上解锁");
    const esp_err_t err = in.kind == PosLinkInputKey ? pos_input_inject_key((PosLinkKey)in.key, in.long_press)
                                                     : pos_input_inject_tap(in.x, in.y);
    if (err == ESP_ERR_INVALID_STATE) return link_send_error(r, PosLinkErrLocked, "设备已锁屏，请先在设备上解锁");
    if (err == ESP_ERR_NO_MEM) return link_send_error(r, PosLinkErrBusy, "设备输入队列已满，请稍后再试");
    if (err == ESP_ERR_INVALID_ARG) return link_send_error(r, PosLinkErrBadRequest, NULL);
    if (err != ESP_OK) return link_send_error(r, PosLinkErrInternal, NULL);
    return link_send_ok(r);
}

/* ---- /logs ---- */

static esp_err_t r_logs(httpd_req_t* r) {
    uint32_t after = 0, wait = 0;
    if (!pos_link_query_u32(r->uri, "after", 0, &after) || !pos_link_query_u32(r->uri, "wait", 0, &wait)) {
        return link_send_error(r, PosLinkErrBadRequest, NULL);
    }
    if (wait > WAIT_MAX_MS) return link_send_error(r, PosLinkErrBadRequest, "wait 超出 0..15000");
    uint32_t newest = pos_logring_wait(after, 0);
    if (after > newest) after = 0;  // seq from before a restart
    const uint32_t start = link_now_ms();
    while (newest <= after && !stopping()) {
        const uint32_t spent = link_now_ms() - start;
        if (spent >= wait) break;
        const uint32_t left = wait - spent;
        newest = pos_logring_wait(after, left < WAIT_SLICE_MS ? left : WAIT_SLICE_MS);
    }
    PosLogLine* lines = link_psram_alloc(sizeof(PosLogLine) * LOG_LINES_MAX);
    PosLinkLogView* views = link_psram_alloc(sizeof(PosLinkLogView) * LOG_LINES_MAX);
    if (lines == NULL || views == NULL) {
        heap_caps_free(lines);
        heap_caps_free(views);
        return link_send_error(r, PosLinkErrInternal, NULL);
    }
    uint32_t dropped = 0;
    int count = newest > after ? pos_logring_read(after, lines, LOG_LINES_MAX, &dropped) : 0;
    if (count < 0) count = 0;
    for (int i = 0; i < count; i++) {
        lines[i].tag[sizeof(lines[i].tag) - 1] = '\0';
        lines[i].text[sizeof(lines[i].text) - 1] = '\0';
        views[i] = (PosLinkLogView){ lines[i].seq, lines[i].ms, lines[i].level, lines[i].tag, lines[i].text };
    }
    const uint32_t next = count > 0 ? lines[count - 1].seq : after;
    PosLinkJson j;
    pos_link_json_init(&j, link_psram_realloc);
    pos_link_json_logs(&j, views, count, next, dropped);
    const esp_err_t err = link_send_json(r, 200, &j);
    pos_link_json_free(&j);
    heap_caps_free(lines);
    heap_caps_free(views);
    return err;
}

static esp_err_t r_log_events(httpd_req_t* r) {
    uint32_t old = 0;
    if (!pos_link_query_u32(r->uri, "old", 0, &old)) return link_send_error(r, PosLinkErrBadRequest, NULL);
    if (!link_card_ready()) return link_send_error(r, PosLinkErrNoCard, NULL);
    const char* path = pos_evlog_path(old == 1);
    FILE* f = path != NULL ? fopen(path, "rb") : NULL;
    if (f == NULL) return link_send_error(r, PosLinkErrNotFound, "没有事件日志");
    char* buf = link_psram_alloc(4096);
    if (buf == NULL) {
        fclose(f);
        return link_send_error(r, PosLinkErrInternal, NULL);
    }
    common_headers(r, 200);
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    esp_err_t err = ESP_OK;
    size_t n;
    while (err == ESP_OK && (n = fread(buf, 1, 4096, f)) > 0) err = httpd_resp_send_chunk(r, buf, (ssize_t)n);
    if (err == ESP_OK) err = httpd_resp_send_chunk(r, NULL, 0);
    fclose(f);
    heap_caps_free(buf);
    return err;
}

/* ---- /reboot ---- */

static esp_err_t reboot_job(void* arg) {
    (void)arg;
    return pos_sys_reboot(1000);
}

static esp_err_t r_reboot(httpd_req_t* r) {
    link_lock();
    const bool ota = g_link->ota.state != PosLinkOtaIdle;
    link_unlock();
    if (ota) return link_send_error(r, PosLinkErrBusy, "正在升级");
    if (link_sys_call(reboot_job, NULL) != ESP_OK) return link_send_error(r, PosLinkErrBusy, "正在升级");
    ESP_LOGI(TAG, "link: reboot requested by the computer");
    return link_send_ok(r);
}

/* ---- OTA ---- */

typedef struct {
    uint32_t size;
    const uint8_t* sha;
    const char* version;
    const void* data;
    size_t len;
    PosOtaResult res;
} OtaCall;

static esp_err_t ota_check_job(void* a) {
    OtaCall* c = (OtaCall*)a;
    c->res = pos_ota_check(c->size);
    return ESP_OK;
}
static esp_err_t ota_begin_job(void* a) {
    OtaCall* c = (OtaCall*)a;
    c->res = pos_ota_begin(c->size, c->sha, c->version);
    return ESP_OK;
}
static esp_err_t ota_write_job(void* a) {
    OtaCall* c = (OtaCall*)a;
    c->res = pos_ota_write(c->data, c->len);
    return ESP_OK;
}
static esp_err_t ota_finish_job(void* a) {
    OtaCall* c = (OtaCall*)a;
    c->res = pos_ota_finish();
    return ESP_OK;
}
static esp_err_t ota_abort_job(void* a) {
    (void)a;
    pos_ota_abort();
    return ESP_OK;
}
static esp_err_t ota_apply_job(void* a) {
    (void)a;
    return pos_ota_apply(1000);
}

/* End the session (state lock held by the caller). */
static void ota_end_locked(void) {
    memcpy(g_link->ota_dead, g_link->ota.id, sizeof(g_link->ota_dead));
    memset(&g_link->ota, 0, sizeof(g_link->ota));
}

static esp_err_t ota_unknown(httpd_req_t* r, const char* id) {
    link_lock();
    const bool dead = g_link->ota_dead[0] != '\0' && strcmp(g_link->ota_dead, id) == 0;
    link_unlock();
    return dead ? link_send_error(r, PosLinkErrExpired, "升级会话已结束") : link_send_error(r, PosLinkErrNotFound, NULL);
}

static esp_err_t r_ota_begin(httpd_req_t* r) {
    char body[POS_LINK_BODY_MAX + 1];
    const int n = link_read_body(r, body, POS_LINK_BODY_MAX);
    if (n == -2) return link_send_error(r, PosLinkErrTooLarge, NULL);
    PosLinkOtaReq q;
    if (n < 0 || !pos_link_parse_ota_begin(body, (size_t)n, &q)) return link_send_error(r, PosLinkErrBadRequest, NULL);

    OtaCall c = { .size = q.size };
    (void)link_sys_call(ota_check_job, &c);
    link_lock();
    const bool own = g_link->ota.state != PosLinkOtaIdle;
    if (c.res != PosOtaLocked && !own && c.res == PosOtaOk) {
        g_link->ota.state = PosLinkOtaPrompt;
        g_link->ota.size = q.size;
        g_link->ota.last_ms = link_now_ms();
        g_link->ota.id[0] = '\0';
    }
    link_unlock();
    const char* msg = NULL;
    if (c.res == PosOtaLocked) return link_send_error(r, PosLinkErrLocked, NULL);
    if (own || c.res == PosOtaBusy) return link_send_error(r, PosLinkErrBusy, "设备正忙或已有升级在进行");
    if (c.res != PosOtaOk) {
        const PosLinkErr e = ota_err(c.res, &msg);
        return link_send_error(r, e, msg);
    }

    PosLinkPrompt prompt;
    memset(&prompt, 0, sizeof(prompt));
    prompt.kind = PosLinkPromptOta;
    prompt.id = link_next_prompt_id();
    memcpy(prompt.version, q.version, sizeof(prompt.version));
    if (pos_link_prompt_show(&prompt) != ESP_OK) {
        link_lock();
        memset(&g_link->ota, 0, sizeof(g_link->ota));
        link_unlock();
        if (pos_power_is_locked()) return link_send_error(r, PosLinkErrLocked, NULL);
        return link_send_error(r, PosLinkErrBusy, "设备不在桌面");
    }
    ESP_LOGI(TAG, "link: OTA to %s (%u bytes) waiting for the user", q.version, (unsigned)q.size);
    PosLinkAnswer a = PosLinkAnswerPending;
    const uint32_t start = link_now_ms();
    while ((a = pos_link_prompt_answer(prompt.id)) == PosLinkAnswerPending) {
        if ((uint32_t)(link_now_ms() - start) >= POS_LINK_OTA_PROMPT_MS || stopping()) break;
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    if (a != PosLinkAnswerAccept) {
        if (a == PosLinkAnswerPending) pos_link_prompt_close(prompt.id);
        link_lock();
        memset(&g_link->ota, 0, sizeof(g_link->ota));
        link_unlock();
        ESP_LOGI(TAG, "link: OTA %s", a == PosLinkAnswerCancel ? "declined" : "not confirmed");
        if (a == PosLinkAnswerCancel) return link_send_error(r, PosLinkErrDeclined, "用户在设备上取消了升级");
        return link_send_error(r, PosLinkErrExpired, "设备上没有确认升级");
    }

    c.sha = q.sha256;
    c.version = q.version;
    (void)link_sys_call(ota_begin_job, &c);
    if (c.res != PosOtaOk) {
        link_lock();
        memset(&g_link->ota, 0, sizeof(g_link->ota));
        link_unlock();
        const PosLinkErr e = ota_err(c.res, &msg);
        return link_send_error(r, e, msg);
    }
    uint8_t rnd[8];
    esp_fill_random(rnd, sizeof(rnd));
    char id[17];
    pos_link_hex(rnd, sizeof(rnd), id);
    link_lock();
    g_link->ota.state = PosLinkOtaOpen;
    memcpy(g_link->ota.id, id, sizeof(id));
    g_link->ota.last_ms = link_now_ms();
    link_unlock();
    ESP_LOGI(TAG, "link: OTA accepted, session %s", id);

    PosLinkJson j;
    pos_link_json_init(&j, link_psram_realloc);
    pos_link_json_obj_begin(&j);
    pos_link_json_key(&j, "ok");
    pos_link_json_bool(&j, true);
    pos_link_json_key(&j, "ota_id");
    pos_link_json_str(&j, id);
    pos_link_json_obj_end(&j);
    const esp_err_t err = link_send_json(r, 200, &j);
    pos_link_json_free(&j);
    return err;
}

static esp_err_t r_ota_put(httpd_req_t* r, const char* id) {
    link_lock();
    const bool open = pos_link_ota_match(&g_link->ota, id, 1u << PosLinkOtaOpen);
    const bool busy = !open && pos_link_ota_match(&g_link->ota, id, (1u << PosLinkOtaWriting) | (1u << PosLinkOtaDone));
    const uint32_t size = g_link->ota.size;
    const bool size_ok = r->content_len == size;
    if (open && size_ok) {
        g_link->ota.state = PosLinkOtaWriting;
        g_link->ota.last_ms = link_now_ms();
    } else if (open) {
        ota_end_locked();  // protocol §4: a wrong Content-Length voids the session
    }
    link_unlock();
    if (busy) return link_send_error(r, PosLinkErrBusy, "这次升级已在写入或已完成");
    if (!open) return ota_unknown(r, id);
    if (!size_ok) {
        (void)link_sys_call(ota_abort_job, NULL);
        ESP_LOGW(TAG, "link: OTA voided, Content-Length differs from size");
        return link_send_error(r, PosLinkErrBadRequest, "Content-Length 与 size 不一致，这次升级已作废");
    }

    char* buf = link_psram_alloc(POS_LINK_CHUNK);
    OtaCall c = { 0 };
    size_t got = 0;
    bool io_ok = buf != NULL;
    c.res = PosOtaOk;
    while (io_ok && got < size) {
        const size_t want = size - got < POS_LINK_CHUNK ? size - got : POS_LINK_CHUNK;
        const int n = stopping() ? -1 : link_recv(r, buf, want);
        if (n <= 0) {
            io_ok = false;
            break;
        }
        c.data = buf;
        c.len = (size_t)n;
        (void)link_sys_call(ota_write_job, &c);
        if (c.res != PosOtaOk) break;
        got += (size_t)n;
        link_lock();
        g_link->ota.last_ms = link_now_ms();
        link_unlock();
    }
    heap_caps_free(buf);
    if (!io_ok || c.res != PosOtaOk) {
        (void)link_sys_call(ota_abort_job, NULL);
        link_lock();
        ota_end_locked();
        link_unlock();
        ESP_LOGW(TAG, "link: OTA aborted after %u of %u bytes", (unsigned)got, (unsigned)size);
        if (!io_ok) return buf == NULL ? link_send_error(r, PosLinkErrInternal, NULL) : ESP_FAIL;
        const char* msg = NULL;
        const PosLinkErr e = ota_err(c.res, &msg);
        return link_send_error(r, e, msg);
    }
    (void)link_sys_call(ota_finish_job, &c);
    link_lock();
    if (c.res == PosOtaOk) {
        g_link->ota.state = PosLinkOtaDone;
        g_link->ota.last_ms = link_now_ms();
    } else {
        ota_end_locked();  // pos_ota_finish already dropped the session
    }
    link_unlock();
    if (c.res != PosOtaOk) {
        const char* msg = NULL;
        const PosLinkErr e = ota_err(c.res, &msg);
        ESP_LOGW(TAG, "link: OTA image rejected (%d)", (int)c.res);
        return link_send_error(r, e, msg);
    }
    ESP_LOGI(TAG, "link: OTA image written and verified");
    return link_send_ok(r);
}

static esp_err_t r_ota_apply(httpd_req_t* r, const char* id) {
    link_lock();
    const bool done = pos_link_ota_match(&g_link->ota, id, 1u << PosLinkOtaDone);
    const bool other = !done && pos_link_ota_match(&g_link->ota, id, 0xFFu);
    link_unlock();
    if (other) return link_send_error(r, PosLinkErrBusy, "镜像还没有写完");
    if (!done) return ota_unknown(r, id);
    if (link_sys_call(ota_apply_job, NULL) != ESP_OK) return link_send_error(r, PosLinkErrInternal, NULL);
    ESP_LOGI(TAG, "link: OTA apply, restarting");
    return link_send_ok(r);
}

static esp_err_t r_ota_delete(httpd_req_t* r, const char* id) {
    link_lock();
    const bool can = pos_link_ota_match(&g_link->ota, id, (1u << PosLinkOtaOpen) | (1u << PosLinkOtaDone));
    const bool writing = !can && pos_link_ota_match(&g_link->ota, id, 1u << PosLinkOtaWriting);
    link_unlock();
    if (writing) return link_send_error(r, PosLinkErrBusy, "正在写入");
    if (!can) return ota_unknown(r, id);
    (void)link_sys_call(ota_abort_job, NULL);
    link_lock();
    ota_end_locked();
    link_unlock();
    ESP_LOGI(TAG, "link: OTA dropped by the computer");
    return link_send_ok(r);
}

void link_http_tick(uint32_t now) {
    link_lock();
    const bool idle = pos_link_ota_idle(&g_link->ota, now);
    if (idle) ota_end_locked();
    link_unlock();
    if (idle) {
        pos_ota_abort();  // system task
        ESP_LOGI(TAG, "link: OTA session timed out");
    }
}

/* ---- dispatch ---- */

static PosLinkMethod method_of(int m) {
    switch (m) {
        case HTTP_POST: return PosLinkPost;
        case HTTP_PUT: return PosLinkPut;
        case HTTP_DELETE: return PosLinkDelete;
        default: return PosLinkGet;
    }
}

static esp_err_t handle(httpd_req_t* r) {
    PosLinkRoute route;
    const PosLinkRouteResult rr = pos_link_route_parse(method_of(r->method), r->uri, &route);
    if (rr != PosLinkRouteOk) {
        drain(r);
        return link_send_error(r, rr == PosLinkRouteBadName ? PosLinkErrBadRequest : PosLinkErrNotFound,
                               rr == PosLinkRouteBadName ? "名字不合规" : NULL);
    }
    int slot = -1;
    if (pos_link_route_needs_auth(route.id)) {
        slot = auth_slot(r, true);
        if (slot < 0) {
            drain(r);
            return link_send_error(r, PosLinkErrUnauthorized, NULL);
        }
    }
    switch (route.id) {
        case PosLinkRouteHello: return r_hello(r);
        case PosLinkRoutePairRequest: return r_pair_request(r);
        case PosLinkRoutePairConfirm: return r_pair_confirm(r);
        case PosLinkRoutePairDelete: return r_pair_delete(r, slot);
        case PosLinkRouteInfo: return r_info(r);
        case PosLinkRouteScreen: return r_screen(r);
        case PosLinkRouteInput: return r_input(r);
        case PosLinkRouteApps: return link_apps_list(r);
        case PosLinkRouteAppIcon: return link_apps_icon(r, route.dir);
        case PosLinkRouteAppStagePut: return link_apps_stage_put(r, route.dir, route.path, slot);
        case PosLinkRouteAppCommit: return link_apps_commit(r, route.dir, slot);
        case PosLinkRouteAppStageDelete: return link_apps_stage_delete(r, route.dir, slot);
        case PosLinkRouteAppDelete: return link_apps_delete(r, route.dir, slot);
        case PosLinkRouteAppLaunch: return link_apps_launch(r, route.dir);
        case PosLinkRouteAppStop: return link_apps_stop(r);
        case PosLinkRouteAppEnable: return link_apps_enable(r, route.dir);
        case PosLinkRouteLogs: return r_logs(r);
        case PosLinkRouteLogEvents: return r_log_events(r);
        case PosLinkRouteOtaBegin: return r_ota_begin(r);
        case PosLinkRouteOtaPut: return r_ota_put(r, route.ota_id);
        case PosLinkRouteOtaApply: return r_ota_apply(r, route.ota_id);
        case PosLinkRouteOtaDelete: return r_ota_delete(r, route.ota_id);
        case PosLinkRouteReboot: return r_reboot(r);
        default: return link_send_error(r, PosLinkErrNotFound, NULL);
    }
}

static void finish(httpd_req_t* r) {
    httpd_handle_t hd = r->handle;
    const int fd = httpd_req_to_sockfd(r);
    httpd_req_async_handler_complete(r);
    if (fd >= 0) httpd_sess_trigger_close(hd, fd);
}

static void worker_task(void* arg) {
    (void)arg;
    for (;;) {
        httpd_req_t* r = NULL;
        if (xQueueReceive(g_link->work_q, &r, portMAX_DELAY) != pdTRUE || r == NULL) continue;
        (void)handle(r);
        finish(r);
        link_lock();
        g_link->inflight--;
        g_link->idle_workers++;
        link_unlock();
    }
}

void link_http_workers_start(void) {
    for (int i = 0; i < POS_LINK_WORKERS; i++) {
        char name[12];
        snprintf(name, sizeof(name), "link_w%d", i);
        if (xTaskCreatePinnedToCoreWithCaps(worker_task, name, WORKER_STACK, NULL, 3, NULL, tskNO_AFFINITY,
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS) {
            link_lock();
            g_link->idle_workers++;
            link_unlock();
        } else {
            ESP_LOGW(TAG, "link: worker %d not started", i);
        }
    }
}

/* httpd task: hand the request to a worker, or refuse at once. */
static esp_err_t dispatch(httpd_req_t* req) {
    // No route takes a body above the 4 MB app file: refuse it here, before the
    // server would wait for that body, and close the socket (ESP_FAIL) so nothing
    // tries to drain it (protocol §4: 413 or a reset).
    if (req->content_len > POS_LINK_STAGE_FILE_MAX) {
        (void)link_send_error(req, PosLinkErrTooLarge, "请求体超过 4 MB");
        return ESP_FAIL;
    }
    link_lock();
    const bool ok = g_link->accepting && g_link->idle_workers > 0;
    if (ok) {
        g_link->idle_workers--;
        g_link->inflight++;
    }
    link_unlock();
    if (!ok) {
        return link_send_error(req, PosLinkErrBusy, "设备连接数已满，请稍后再试");
    }
    httpd_req_t* copy = NULL;
    if (httpd_req_async_handler_begin(req, &copy) != ESP_OK ||
        xQueueSend(g_link->work_q, &copy, 0) != pdTRUE) {
        if (copy != NULL) httpd_req_async_handler_complete(copy);
        link_lock();
        g_link->idle_workers++;
        g_link->inflight--;
        link_unlock();
        return link_send_error(req, PosLinkErrInternal, NULL);
    }
    return ESP_OK;
}

static esp_err_t not_found(httpd_req_t* req, httpd_err_code_t code) {
    (void)code;
    return link_send_error(req, PosLinkErrNotFound, NULL);
}

esp_err_t link_http_start(void) {
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = POS_LINK_HTTP_PORT;
    cfg.ctrl_port = POS_LINK_HTTP_PORT + 2;  // 7882, internal loopback socket
    cfg.max_open_sockets = 4;
    cfg.max_uri_handlers = 4;
    cfg.backlog_conn = 4;
    cfg.stack_size = HTTPD_STACK;
    cfg.task_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    cfg.task_priority = 4;
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.lru_purge_enable = false;
    cfg.recv_wait_timeout = 5;
    cfg.send_wait_timeout = 10;
    httpd_handle_t hd = NULL;
    esp_err_t err = httpd_start(&hd, &cfg);
    if (err != ESP_OK) return err;
    static const httpd_method_t k_methods[] = { HTTP_GET, HTTP_POST, HTTP_PUT, HTTP_DELETE };
    for (size_t i = 0; i < sizeof(k_methods) / sizeof(k_methods[0]) && err == ESP_OK; i++) {
        const httpd_uri_t u = { .uri = "/api/v1/*", .method = k_methods[i], .handler = dispatch, .user_ctx = NULL };
        err = httpd_register_uri_handler(hd, &u);
    }
    if (err == ESP_OK) err = httpd_register_err_handler(hd, HTTPD_404_NOT_FOUND, not_found);
    if (err != ESP_OK) {
        httpd_stop(hd);
        return err;
    }
    link_lock();
    g_link->httpd = hd;
    link_unlock();
    return ESP_OK;
}

void link_http_stop(void) {
    link_lock();
    httpd_handle_t hd = g_link->httpd;
    g_link->httpd = NULL;
    link_unlock();
    if (hd != NULL) httpd_stop(hd);
}
