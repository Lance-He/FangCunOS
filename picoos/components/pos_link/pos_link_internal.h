/*
 * pos_link internals shared by pos_link.c (watcher / system task, pairing store,
 * status), pos_link_http.c (server, routes) and pos_link_apps.c (app routes).
 *
 * Threads (all created once, kept for the whole boot):
 *   - "pos_link"   internal-RAM stack. The watcher: starts / stops the server,
 *                  answers discovery (UDP 7881, polled), runs the time-outs, and
 *                  executes every job that may touch the SPI flash (NVS, OTA,
 *                  pos_sys_info): with CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY a
 *                  task whose stack is in PSRAM must not run flash operations
 *                  (spi_flash asserts esp_task_stack_is_sane_cache_disabled()).
 *   - httpd task   PSRAM stack (task_caps). Only hands requests to the workers.
 *   - "link_wN" x4 PSRAM stacks. One request each (async handler), so long polls
 *                  (screen, logs, the 60 s OTA prompt) do not block the others.
 * Big buffers (frame, upload chunks, JSON bodies) are PSRAM allocations.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "pos_link.h"
#include "pos_link_auth.h"
#include "pos_link_json.h"
#include "pos_link_req.h"

#define POS_LINK_TAG "pos_link"
#define POS_LINK_NVS_NS "picoos_link"
#define POS_LINK_NVS_KEY_HOSTS "hosts"
#define POS_LINK_MODEL "RDP-G01-W"
#define POS_LINK_WORKERS 4
#define POS_LINK_HOLD_MS 20000u  // PC connection mode ends 20 s after the last authorised request (> the 15 s long-poll; the PC heartbeats every 3 s)
#define POS_LINK_STAGE_FILE_MAX (4u * 1024u * 1024u)
#define POS_LINK_CHUNK 16384u
#define POS_LINK_APP_DIR_BYTES 65   ///< app directory = app id, up to 64 characters

typedef struct {
    SemaphoreHandle_t mu;          ///< guards everything below except the frame
    bool enabled;
    bool running;
    bool accepting;                ///< false while stopping: the dispatcher refuses
    bool stopping;                 ///< long waits and uploads give up
    char ip[16];
    httpd_handle_t httpd;

    /* identity, filled when the server starts (on the system task) */
    char os_version[32];           ///< esp_app_get_description()->version
    char build[9];
    char device_id[13];
    char name[10];
    char* hello_udp;               ///< PSRAM, the discovery reply
    size_t hello_udp_len;
    PosLinkRate disc_rate;
    int udp;                       ///< discovery socket or -1

    /* pairing */
    PosLinkHosts hosts;
    uint8_t hosts_seen;            ///< bit per slot: LRU stamp already saved this run
    bool hosts_dirty;
    PosLinkPair pair;
    PosLinkRate pair_rate;
    uint32_t prompt_seq;

    /* keep-awake */
    bool hold;
    uint32_t last_auth_ms;

    /* OTA and app staging */
    PosLinkOta ota;
    char ota_dead[17];             ///< id of the last ended session (-> 410)
    PosLinkStages stages;

    /* workers */
    QueueHandle_t work_q;          ///< httpd_req_t* (async copies)
    QueueHandle_t sys_q;           ///< PosLinkJob*
    int idle_workers;
    int inflight;

    /* screen */
    SemaphoreHandle_t frame_mu;
    uint8_t* frame;                ///< POS_LINK_SCREEN_BYTES, PSRAM, while running
} PosLinkState;

extern PosLinkState* g_link;

uint32_t link_now_ms(void);
void link_lock(void);
void link_unlock(void);
void* link_psram_realloc(void* p, size_t n);
void* link_psram_alloc(size_t n);

/// Run `fn(arg)` on a task whose stack is in internal RAM: directly when the
/// caller's stack already is, else on the system task (waits for the result).
typedef esp_err_t (*PosLinkSysFn)(void* arg);
esp_err_t link_sys_call(PosLinkSysFn fn, void* arg);

/// Next prompt id (never 0).
uint32_t link_next_prompt_id(void);
/// Save the paired hosts (system task). ESP_OK or the NVS error.
esp_err_t link_hosts_save(void);

/* pos_link_http.c */
esp_err_t link_http_start(void);
void link_http_stop(void);
void link_http_workers_start(void);
/// Called by the watcher every tick while running.
void link_http_tick(uint32_t now);

/* Response helpers (pos_link_http.c), for pos_link_apps.c too. */
esp_err_t link_send_json(httpd_req_t* r, int status, PosLinkJson* j);
esp_err_t link_send_error(httpd_req_t* r, PosLinkErr e, const char* message);
esp_err_t link_send_ok(httpd_req_t* r);
const char* link_status_line(int status);
/// Read the whole body (<= max bytes) into `buf` (NUL-terminated). Returns the
/// length, -1 on a receive error, -2 when the body is larger than `max`.
int link_read_body(httpd_req_t* r, char* buf, size_t max);
/// Receive the next part of the body, retrying time-outs a few times. <= 0 on error.
int link_recv(httpd_req_t* r, char* buf, size_t len);
bool link_card_ready(void);

/* pos_link_apps.c */
esp_err_t link_apps_list(httpd_req_t* r);
esp_err_t link_apps_icon(httpd_req_t* r, const char* dir);
/// `owner`: paired-host slot of the calling computer (a staging session belongs to one computer).
esp_err_t link_apps_stage_put(httpd_req_t* r, const char* dir, const char* path, int owner);
esp_err_t link_apps_commit(httpd_req_t* r, const char* dir, int owner);
esp_err_t link_apps_stage_delete(httpd_req_t* r, const char* dir, int owner);
esp_err_t link_apps_delete(httpd_req_t* r, const char* dir, int owner);
/* M5 (protocol §3.6.1) */
esp_err_t link_apps_launch(httpd_req_t* r, const char* dir);
esp_err_t link_apps_stop(httpd_req_t* r);
esp_err_t link_apps_enable(httpd_req_t* r, const char* dir);
/// System task: staging sessions idle for 10 min.
void link_apps_tick(uint32_t now);
/// System task, when the server starts: remove leftovers of an earlier run
/// (.staging) and put back an app left in .trash by an interrupted swap.
void link_apps_recover(void);
