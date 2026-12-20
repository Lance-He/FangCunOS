/*
 * Network and time (M2.2 spec §5.1 + persistent Wi-Fi): Wi-Fi scan, connect,
 * disconnect, reconnect, SNTP, manual time.
 *
 * - When a network is connected, Wi-Fi STA stays active in modem power-save mode
 *   while the device is awake so the top-left status bar icon reflects live state
 *   and Time Settings can sync on demand.
 * - M3 §2.3: boot auto-connect and the reconnect after waking follow the wifi_auto
 *   setting; with ntp_auto on, SNTP runs right after every good connect and then
 *   every 6 h while connected (PosNetSched, driven from pos_net_poll()).
 * - M3.5 (spec §5): up to POS_NET_SAVED_MAX networks in NVS "picoos_net", keys
 *   s<k> / p<k> (slot k = 0..4) and "order" (slots, most recently connected first).
 *   The M2.2 single entry (keys "ssid" / "pass") is copied into the list when
 *   "order" does not exist yet; those old keys are left in place.
 * - Auto-connect (spec §5, wifi_auto on, unlocked, not connected, no user "断开",
 *   idle): a round scans, then tries the strongest saved network (3 attempts) and
 *   the next one, at most 2 per round. Rounds: at once after boot / wake / link
 *   drop, every 60 s for 10 min, then every 5 min, until connected (PosNetAuto).
 *   NVS is never erased: when nvs_flash_init() reports no free pages or a new
 *   version, the network is marked unavailable (PosNetResultStorage). The Wi-Fi
 *   driver's own NVS use is off (nvs_enable = 0, PHY data not stored), so nothing
 *   outside "picoos_net" is written.
 * - The password is copied into the worker's state, used for esp_wifi_set_config()
 *   and saved to NVS, then wiped. It is never logged or shown.
 */
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "pos_hal_rtc.h"
#include "pos_m22_logic.h"
#include "pos_mutex.h"
#include "pos_svc_internal.h"
#include "pos_svc_util.h"
#include "pos_thread.h"

static const char* TAG = POS_SVC_TAG;

_Static_assert((int)WIFI_REASON_NO_AP_FOUND == (int)POS_WIFI_REASON_NO_AP_FOUND &&
                   (int)WIFI_REASON_AUTH_FAIL == (int)POS_WIFI_REASON_AUTH_FAIL &&
                   (int)WIFI_REASON_AUTH_EXPIRE == (int)POS_WIFI_REASON_AUTH_EXPIRE &&
                   (int)WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT == (int)POS_WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT &&
                   (int)WIFI_REASON_HANDSHAKE_TIMEOUT == (int)POS_WIFI_REASON_HANDSHAKE_TIMEOUT &&
                   (int)WIFI_REASON_MIC_FAILURE == (int)POS_WIFI_REASON_MIC_FAILURE &&
                   (int)WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY ==
                       (int)POS_WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY &&
                   (int)WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD ==
                       (int)POS_WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD &&
                   (int)WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD == (int)POS_WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD,
               "Wi-Fi reason codes in pos_m22_logic.h");

#define NVS_NAMESPACE "picoos_net"
#define NVS_KEY_SSID "ssid"
#define NVS_KEY_CREDS "pass"        // M2.2 single entry: read once for the migration
#define NVS_KEY_ORDER "order"
#define NVS_ORDER_TEXT_MAX (POS_NET_SAVED_MAX + 2)

#define SCAN_TIMEOUT_MS 10000u
#define CONNECT_TIMEOUT_MS 15000u
#define SNTP_TIMEOUT_MS 10000u
#define WAIT_SLICE_MS 250u
#define BOOT_CONNECT_DELAY_MS 2000u
// The saved network gets up to 3 attempts (boot / wake auto-connect often hits a
// handshake timeout that the driver reports like a wrong password). Backoff grows
// 2 s, 4 s. A newly entered password gets one attempt so a typo is reported at once.
#define RECONNECT_ATTEMPTS 3
#define RECONNECT_BACKOFF_MS 2000u
#define SCAN_RECORDS_MAX 48
#define UTC_OFFSET_SEC (8 * 3600)
#define TIME_MIN_UTC 1704067200u   // 2024-01-01: anything earlier is not a real time

#define BIT_SCAN_DONE BIT0
#define BIT_CONNECTED BIT1
#define BIT_DISCONNECTED BIT2
#define BIT_GOT_IP BIT3
#define BIT_CANCEL BIT4

typedef enum {
    OpScan,
    OpConnect,      // connect with the given network and save it (stays connected; SNTP via the schedule)
    OpReconnect,    // user "连接": one auto round (strongest saved network)
    OpAutoRound,    // automatic round: scan, then the strongest saved networks (at most 2)
    OpConnectSaved, // connect one saved network by name with its stored password
    OpSync,         // run SNTP over the already-connected Wi-Fi
    OpDisconnect,   // explicit user disconnect
    OpDropCleanup,  // tear down Wi-Fi after unexpected link loss
} Op;

static struct {
    PosMutex* lock;              // guards status, scan list, busy
    EventGroupHandle_t bits;
    bool inited;
    bool nvs_ok;
    bool wifi_broken;            // esp_wifi_init() failed once: unavailable until reboot
    bool wifi_on;
    bool user_disconnected;
    bool locked;                 // between pos_net_stop() (sleep / shutdown; M4: not a plain lock) and pos_net_on_wake()
    bool wifi_auto_last;         // to start a round when wifi_auto is switched on
    bool round_tried;            // the running round tried a network (its result is shown)
    volatile bool kick_pending;  // another thread asks pos_net_poll() for a round now
    PosNetAuto autoc;            // auto-connect cadence (poll thread only)
    PosNetOrder order;           // saved networks by recency (guarded by lock)
    char saved[POS_NET_SAVED_MAX][POS_NET_SSID_MAX + 1];   // SSID per slot (guarded by lock)
    uint32_t boot_ms;
    uint32_t last_rssi_ms;
    PosNetSched sched;           // M3 §2.3 automatic time sync (guarded by lock)
    volatile bool link_dropped;
    PosNetStatus st;             // available / configured / connected / ssid / activity / results
    PosNetAp scan[POS_NET_SCAN_MAX];
    int scan_n;
    PosThread* thread;
    volatile bool busy;
    volatile bool cancel;
    volatile int disc_reason;
    volatile bool associated;
    esp_netif_t* sta;
    bool netif_ready;
    // Arguments of the running operation. Cleared when it ends.
    Op op;
    char ssid[POS_NET_SSID_MAX + 1];
    char key_buf[POS_NET_PASS_MAX + 1];
} s;

static void lock(void) { (void)pos_mutex_acquire(s.lock, POS_FOREVER); }
static void unlock(void) { (void)pos_mutex_release(s.lock); }

static void wipe(void* p, size_t n) {
    volatile uint8_t* b = p;
    while (n--) *b++ = 0;
}

static const char* result_word(PosNetResult r) {
    switch (r) {
        case PosNetResultOk: return "ok";
        case PosNetResultNoConfig: return "no-config";
        case PosNetResultNotFound: return "not-found";
        case PosNetResultAuthFailed: return "auth-failed";
        case PosNetResultNoIp: return "no-ip";
        case PosNetResultNtpTimeout: return "ntp-timeout";
        case PosNetResultCancelled: return "cancelled";
        case PosNetResultStorage: return "storage";
        case PosNetResultError: return "error";
        default: return "none";
    }
}

static void set_activity(PosNetActivity a) {
    lock();
    s.st.activity = a;
    unlock();
    pos_desktop_post_sys(PosSysEventNet);
}

/* ---- NVS: only the picoos_net namespace ---- */

static void slot_key(char* out, size_t size, char kind, int slot) { snprintf(out, size, "%c%d", kind, slot); }

// Slot of a saved SSID, -1 if not saved. Call with the lock held.
static int saved_find_locked(const char* ssid) {
    for (int i = 0; i < s.order.n; i++) {
        const int slot = s.order.slot[i];
        if (strcmp(s.saved[slot], ssid) == 0) return slot;
    }
    return -1;
}

// Most recent saved SSID into st.ssid while not connected. Call with the lock held.
static void status_ssid_locked(void) {
    s.st.configured = s.order.n > 0;
    if (!s.st.connected) {
        pos_utf8_copy(s.st.ssid, sizeof(s.st.ssid), s.order.n > 0 ? s.saved[s.order.slot[0]] : "");
    }
}

static esp_err_t nvs_write_order(nvs_handle_t h, const PosNetOrder* o) {
    char text[NVS_ORDER_TEXT_MAX];
    pos_net_order_format(o, text, sizeof(text));
    return nvs_set_str(h, NVS_KEY_ORDER, text);
}

// First boot with M3.5: copy the M2.2 single entry into slot 0. Old keys stay.
static void nvs_migrate(nvs_handle_t h, PosNetOrder* o) {
    char ssid[POS_NET_SSID_MAX + 1] = "";
    char key_val[POS_NET_PASS_MAX + 1] = "";
    size_t len = sizeof(ssid);
    const bool have_ssid = nvs_get_str(h, NVS_KEY_SSID, ssid, &len) == ESP_OK && ssid[0] != '\0';
    len = sizeof(key_val);
    const bool have_key = nvs_get_str(h, NVS_KEY_CREDS, key_val, &len) == ESP_OK;
    o->n = 0;
    esp_err_t err = ESP_OK;
    if (have_ssid && have_key) {
        char k[16];
        slot_key(k, sizeof(k), 's', 0);
        err = nvs_set_str(h, k, ssid);
        slot_key(k, sizeof(k), 'p', 0);
        if (err == ESP_OK) err = nvs_set_str(h, k, key_val);
        if (err == ESP_OK) pos_net_order_touch(o, 0);
    }
    wipe(key_val, sizeof(key_val));
    if (err == ESP_OK) err = nvs_write_order(h, o);
    if (err == ESP_OK) err = nvs_commit(h);
    pos_evlog("net saved migrated n=%d %s", o->n, esp_err_to_name(err));
}

static void nvs_load_saved(void) {
    s.order.n = 0;
    if (!s.nvs_ok) return;
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
    char text[NVS_ORDER_TEXT_MAX + 8];
    size_t len = sizeof(text);
    PosNetOrder o;
    const esp_err_t err = nvs_get_str(h, NVS_KEY_ORDER, text, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        nvs_migrate(h, &o);
    } else {
        pos_net_order_parse(err == ESP_OK ? text : "", &o);
    }
    // Keep only slots whose SSID is readable.
    PosNetOrder ok = { 0 };
    for (int i = 0; i < o.n; i++) {
        const int slot = o.slot[i];
        char k[16];
        slot_key(k, sizeof(k), 's', slot);
        len = sizeof(s.saved[slot]);
        if (nvs_get_str(h, k, s.saved[slot], &len) == ESP_OK && s.saved[slot][0] != '\0') {
            ok.slot[ok.n++] = (uint8_t)slot;
        } else {
            s.saved[slot][0] = '\0';
        }
    }
    nvs_close(h);
    s.order = ok;
}

// Stored password of a saved SSID into buf. False if not saved / unreadable.
static bool nvs_load_key(const char* ssid, char* buf, size_t size) {
    buf[0] = '\0';
    lock();
    const int slot = saved_find_locked(ssid);
    unlock();
    nvs_handle_t h;
    if (slot < 0 || !s.nvs_ok || nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return false;
    char k[16];
    slot_key(k, sizeof(k), 'p', slot);
    size_t len = size;
    const esp_err_t err = nvs_get_str(h, k, buf, &len);
    nvs_close(h);
    if (err != ESP_OK) buf[0] = '\0';
    return err == ESP_OK;
}

// After a good connect: store (a new network or a new password) and / or make it
// the most recent. `key_val` NULL: only the recency changes.
static esp_err_t nvs_saved_use(const char* ssid, const char* key_val) {
    if (!s.nvs_ok) return ESP_ERR_INVALID_STATE;
    lock();
    int slot = saved_find_locked(ssid);
    char evicted[POS_NET_SSID_MAX + 1] = "";
    if (slot < 0) {
        if (key_val == NULL) {
            unlock();
            return ESP_ERR_NOT_FOUND;
        }
        slot = pos_net_order_slot_for_new(&s.order);
        if (s.order.n >= POS_NET_SAVED_MAX) pos_utf8_copy(evicted, sizeof(evicted), s.saved[slot]);
    }
    PosNetOrder o = s.order;
    unlock();
    pos_net_order_touch(&o, slot);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    if (key_val != NULL) {
        char k[16];
        slot_key(k, sizeof(k), 's', slot);
        err = nvs_set_str(h, k, ssid);
        slot_key(k, sizeof(k), 'p', slot);
        if (err == ESP_OK) err = nvs_set_str(h, k, key_val);
    }
    if (err == ESP_OK) err = nvs_write_order(h, &o);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return err;
    lock();
    pos_utf8_copy(s.saved[slot], sizeof(s.saved[slot]), ssid);
    s.order = o;
    s.st.configured = true;
    unlock();
    if (evicted[0] != '\0') pos_evlog("net saved evict ssid=%s", evicted);
    return ESP_OK;
}

// Mark the saved networks in a scan copy. Call with the lock held.
static void mark_saved_locked(PosNetAp* aps, int n) {
    for (int i = 0; i < n; i++) aps[i].saved = saved_find_locked(aps[i].ssid) >= 0;
}

/* ---- Wi-Fi on / off ---- */

static void on_event(void* arg, esp_event_base_t base, int32_t id, void* data) {
    (void)arg;
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_SCAN_DONE) {
            xEventGroupSetBits(s.bits, BIT_SCAN_DONE);
        } else if (id == WIFI_EVENT_STA_CONNECTED) {
            s.associated = true;
            xEventGroupSetBits(s.bits, BIT_CONNECTED);
        } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
            const wifi_event_sta_disconnected_t* d = data;
            s.disc_reason = d != NULL ? (int)d->reason : 0;
            s.associated = false;
            if (!s.busy && s.st.connected) s.link_dropped = true;
            xEventGroupSetBits(s.bits, BIT_DISCONNECTED);
        }
    } else if (base == IP_EVENT) {
        if (id == IP_EVENT_STA_GOT_IP) {
            xEventGroupSetBits(s.bits, BIT_GOT_IP);
        } else if (id == IP_EVENT_STA_LOST_IP) {
            s.associated = false;
            if (!s.busy && s.st.connected) s.link_dropped = true;
        }
    }
}

static esp_err_t netif_once(void) {
    if (s.netif_ready) return ESP_OK;
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    if (err == ESP_OK) err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
    if (err == ESP_OK) err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, on_event, NULL);
    if (err != ESP_OK) return err;
    s.netif_ready = true;
    return ESP_OK;
}

static esp_err_t wifi_up(void) {
    if (s.wifi_on) return ESP_OK;
    esp_err_t err = netif_once();
    if (err != ESP_OK) return err;
    s.sta = esp_netif_create_default_wifi_sta();
    if (s.sta == NULL) return ESP_ERR_NO_MEM;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable = 0;  // the driver must not keep its own records in NVS
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        esp_netif_destroy_default_wifi(s.sta);
        s.sta = NULL;
        return err;
    }
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err == ESP_OK) err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) err = esp_wifi_start();
    if (err == ESP_OK) {
        (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        s.wifi_on = true;
    } else {
        (void)esp_wifi_deinit();
        esp_netif_destroy_default_wifi(s.sta);
        s.sta = NULL;
    }
    ESP_LOGI(TAG, "M2: wifi on: %s internal_free=%u", esp_err_to_name(err),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    return err;
}

static void wifi_down(void) {
    if (!s.wifi_on && s.sta == NULL) return;
    if (s.wifi_on) {
        (void)esp_wifi_stop();
        (void)esp_wifi_deinit();
    }
    if (s.sta != NULL) {
        esp_netif_destroy_default_wifi(s.sta);
        s.sta = NULL;
    }
    s.wifi_on = false;
    s.associated = false;
    s.link_dropped = false;
    lock();
    s.st.connected = false;
    s.st.rssi = 0;
    unlock();
    // In the card log too: the serial console is often silent after a lock.
    pos_evlog("wifi off internal_free=%u internal_min=%u",
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
              (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
}

// Wait for any of `want` (or a cancel) up to `timeout_ms`. Returns the bits seen.
static EventBits_t wait_bits(EventBits_t want, uint32_t timeout_ms) {
    return xEventGroupWaitBits(s.bits, want | BIT_CANCEL, pdTRUE, pdFALSE, pdMS_TO_TICKS(timeout_ms));
}

/* ---- Operations (worker thread) ---- */

static void do_scan(void) {
    wifi_scan_config_t sc = { 0 };
    sc.show_hidden = false;
    sc.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    xEventGroupClearBits(s.bits, BIT_SCAN_DONE);
    esp_err_t err = esp_wifi_scan_start(&sc, false);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "M2: wifi scan start: %s", esp_err_to_name(err));
        return;
    }
    const EventBits_t got = wait_bits(BIT_SCAN_DONE, SCAN_TIMEOUT_MS);
    if (!(got & BIT_SCAN_DONE)) {
        (void)esp_wifi_scan_stop();
        return;
    }
    uint16_t n = SCAN_RECORDS_MAX;
    wifi_ap_record_t* recs = pos_svc_psram_alloc(sizeof(wifi_ap_record_t) * SCAN_RECORDS_MAX);
    PosNetRawAp* raw = pos_svc_psram_alloc(sizeof(PosNetRawAp) * SCAN_RECORDS_MAX);
    PosNetAp merged[POS_NET_SCAN_MAX];
    int count = 0;
    if (recs != NULL && raw != NULL && esp_wifi_scan_get_ap_records(&n, recs) == ESP_OK) {
        for (int i = 0; i < n; i++) {
            memcpy(raw[i].ssid, recs[i].ssid, sizeof(raw[i].ssid));
            raw[i].ssid[sizeof(raw[i].ssid) - 1] = '\0';
            raw[i].rssi = recs[i].rssi;
            raw[i].secured = recs[i].authmode != WIFI_AUTH_OPEN;
        }
        count = pos_net_merge_scan(raw, n, merged, POS_NET_SCAN_MAX);
    } else {
        (void)esp_wifi_clear_ap_list();
    }
    pos_svc_psram_free(recs);
    pos_svc_psram_free(raw);
    lock();
    memcpy(s.scan, merged, sizeof(PosNetAp) * (size_t)count);
    s.scan_n = count;
    unlock();
    pos_evlog("net scan n=%d", count);
}

static PosNetResult do_connect(void) {
    wifi_config_t wc;
    memset(&wc, 0, sizeof(wc));
    memcpy(wc.sta.ssid, s.ssid, strnlen(s.ssid, sizeof(wc.sta.ssid)));
    memcpy(wc.sta.password, s.key_buf, strnlen(s.key_buf, sizeof(wc.sta.password)));
    wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wc.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    wc.sta.pmf_cfg.capable = true;
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wc);
    wipe(&wc, sizeof(wc));
    if (err != ESP_OK) return PosNetResultError;

    s.associated = false;
    s.disc_reason = 0;
    xEventGroupClearBits(s.bits, BIT_CONNECTED | BIT_DISCONNECTED | BIT_GOT_IP);
    if (esp_wifi_connect() != ESP_OK) return PosNetResultError;
    const uint32_t t0 = pos_svc_millis();
    while (!pos_ms_elapsed(pos_svc_millis(), t0, CONNECT_TIMEOUT_MS)) {
        const EventBits_t got = wait_bits(BIT_GOT_IP | BIT_DISCONNECTED, WAIT_SLICE_MS);
        if (s.cancel || (got & BIT_CANCEL)) return PosNetResultCancelled;
        if (got & BIT_GOT_IP) return PosNetResultOk;
        if (got & BIT_DISCONNECTED) {
            const PosNetResult r = pos_net_connect_failure(s.disc_reason, false);
            if (r == PosNetResultNotFound || r == PosNetResultAuthFailed) return r;
            vTaskDelay(pdMS_TO_TICKS(500));  // a transient drop: try again until the deadline
            (void)esp_wifi_connect();
        }
    }
    return pos_net_connect_failure(s.disc_reason, s.associated);
}

static PosNetResult do_sntp(int32_t* offset) {
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(
        3, ESP_SNTP_SERVER_LIST("ntp.aliyun.com", "cn.pool.ntp.org", "pool.ntp.org"));
    if (esp_netif_sntp_init(&cfg) != ESP_OK) return PosNetResultError;
    PosNetResult r = PosNetResultNtpTimeout;
    const uint32_t t0 = pos_svc_millis();
    while (!pos_ms_elapsed(pos_svc_millis(), t0, SNTP_TIMEOUT_MS)) {
        if (s.cancel) {
            r = PosNetResultCancelled;
            break;
        }
        if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(WAIT_SLICE_MS)) == ESP_OK) {
            r = PosNetResultOk;
            break;
        }
    }
    esp_netif_sntp_deinit();
    if (r != PosNetResultOk) return r;

    const time_t now = time(NULL);
    if ((uint64_t)now < TIME_MIN_UTC || (uint64_t)now > UINT32_MAX) return PosNetResultError;
    uint32_t old = 0;
    bool synced = false;
    const bool had = pos_hal_rtc_get(&old, &synced) == ESP_OK && synced;
    if (pos_hal_rtc_set((uint32_t)now) != ESP_OK) return PosNetResultError;
    *offset = had ? (int32_t)((int64_t)now - (int64_t)old) : 0;
    pos_status_sync_clock();
    pos_desktop_post_sys(PosSysEventMinute);
    return PosNetResultOk;
}

static PosNetResult connect_sta(bool save) {
    set_activity(PosNetConnecting);
    if (s.wifi_on) {
        lock();
        s.st.connected = false;
        unlock();
        (void)esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(100));
    } else {
        const esp_err_t err = wifi_up();
        if (err != ESP_OK) {
            pos_evlog("net wifi start failed %s", esp_err_to_name(err));
            lock();
            s.wifi_broken = true;
            s.st.available = false;
            unlock();
            return PosNetResultError;
        }
    }
    const int attempts = save ? 1 : RECONNECT_ATTEMPTS;
    PosNetResult r = PosNetResultError;
    for (int i = 1; i <= attempts; i++) {
        r = do_connect();
        if (r == PosNetResultOk) {
            if (i == 1) {
                pos_evlog("net connect ssid=%s ok", s.ssid);
            } else {
                pos_evlog("net connect ssid=%s ok try=%d/%d", s.ssid, i, attempts);
            }
            break;
        }
        // The raw driver reason tells a real wrong password (AUTH_FAIL 202) from a
        // handshake timeout (15 / 204) or a missing AP (201).
        pos_evlog("net connect ssid=%s %s reason=%d assoc=%d try=%d/%d", s.ssid, result_word(r),
                  (int)s.disc_reason, s.associated ? 1 : 0, i, attempts);
        if (r == PosNetResultCancelled || s.cancel || i == attempts) break;
        (void)esp_wifi_disconnect();
        const EventBits_t got = wait_bits(0, RECONNECT_BACKOFF_MS * (uint32_t)i);
        if (s.cancel || (got & BIT_CANCEL)) {
            r = PosNetResultCancelled;
            break;
        }
        set_activity(PosNetConnecting);
    }
    if (r != PosNetResultOk) {
        wifi_down();
        return r;
    }
    // Saved (new network / new password) or made the most recent one.
    const esp_err_t save_err = nvs_saved_use(s.ssid, save ? s.key_buf : NULL);
    if (save_err != ESP_OK) pos_evlog("net save failed %s", esp_err_to_name(save_err));
    wifi_ap_record_t ap;
    const int8_t rssi = (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) ? ap.rssi : 0;
    lock();
    s.st.connected = true;
    s.st.rssi = rssi;
    pos_utf8_copy(s.st.ssid, sizeof(s.st.ssid), s.ssid);
    unlock();
    s.last_rssi_ms = pos_svc_millis();
    s.user_disconnected = false;
    return PosNetResultOk;
}

static PosNetResult sync_over_connected(void) {
    if (!s.wifi_on || !s.st.connected) return PosNetResultError;
    set_activity(PosNetSyncing);
    int32_t offset = 0;
    const PosNetResult r = do_sntp(&offset);
    if (r == PosNetResultOk) {
        uint32_t local = 0;
        (void)pos_status_local_time(&local);
        lock();
        s.st.ever_synced = true;
        s.st.last_sync_local = local;
        s.st.last_offset_sec = offset;
        unlock();
        pos_evlog("time sync ok offset=%ld", (long)offset);
    } else {
        pos_evlog("time sync failed %s", result_word(r));
    }
    return r;
}

// One auto-connect round (also the user's "连接"): scan, then the strongest saved
// networks, at most POS_NET_AUTO_NETS_PER_ROUND, each with the 3-attempt retry.
static PosNetResult do_round(void) {
    s.round_tried = false;
    set_activity(PosNetScanning);
    const esp_err_t err = wifi_up();
    if (err != ESP_OK) {
        pos_evlog("net wifi start failed %s", esp_err_to_name(err));
        lock();
        s.scan_n = 0;
        s.wifi_broken = true;
        s.st.available = false;
        unlock();
        return PosNetResultError;
    }
    do_scan();
    PosNetAp aps[POS_NET_SCAN_MAX];
    lock();
    const int n = s.scan_n;
    memcpy(aps, s.scan, sizeof(PosNetAp) * (size_t)n);
    mark_saved_locked(aps, n);
    unlock();
    pos_evlog("net auto scan n=%d saved=%d", n, pos_net_auto_saved_count(aps, n));
    int pick[POS_NET_AUTO_NETS_PER_ROUND];
    const int k = pos_net_auto_pick(aps, n, POS_NET_AUTO_NETS_PER_ROUND, pick);
    PosNetResult r = PosNetResultNotFound;
    for (int i = 0; i < k && !s.cancel; i++) {
        pos_utf8_copy(s.ssid, sizeof(s.ssid), aps[pick[i]].ssid);
        if (!nvs_load_key(s.ssid, s.key_buf, sizeof(s.key_buf))) continue;
        pos_evlog("net auto pick ssid=%s rssi=%d", s.ssid, (int)aps[pick[i]].rssi);
        s.round_tried = true;
        r = connect_sta(false);
        wipe(s.key_buf, sizeof(s.key_buf));
        if (r == PosNetResultOk || r == PosNetResultCancelled) break;
    }
    if (s.cancel && r != PosNetResultOk) r = PosNetResultCancelled;
    if (r != PosNetResultOk && !s.st.connected) wifi_down();
    return r;
}

static int32_t worker(void* ctx) {
    (void)ctx;
    const Op op = s.op;
    PosNetResult r = PosNetResultNone;
    switch (op) {
        case OpScan: {
            const bool keep_up = s.st.connected && s.wifi_on;
            set_activity(PosNetScanning);
            const esp_err_t err = wifi_up();
            if (err != ESP_OK) {
                pos_evlog("net wifi start failed %s", esp_err_to_name(err));
                lock();
                s.scan_n = 0;
                s.wifi_broken = true;
                s.st.available = false;
                unlock();
                r = PosNetResultError;
            } else {
                do_scan();
                if (!keep_up && !s.st.connected) wifi_down();
            }
            break;
        }
        case OpConnect:
            r = connect_sta(true);
            break;
        case OpReconnect:
        case OpAutoRound:
            r = do_round();
            break;
        case OpConnectSaved:
            if (!nvs_load_key(s.ssid, s.key_buf, sizeof(s.key_buf))) {
                r = PosNetResultNoConfig;
            } else {
                r = connect_sta(false);
            }
            break;
        case OpSync:
            r = sync_over_connected();
            break;
        case OpDisconnect:
            s.user_disconnected = true;
            wifi_down();
            pos_evlog("net disconnected by user");
            r = PosNetResultOk;
            break;
        case OpDropCleanup:
            wifi_down();
            pos_evlog("net link dropped");
            r = PosNetResultError;
            break;
    }
    wipe(s.key_buf, sizeof(s.key_buf));
    const bool shows_result = op == OpConnect || op == OpReconnect || op == OpConnectSaved || op == OpSync ||
                              (op == OpAutoRound && s.round_tried);
    const bool connect_op = op == OpConnect || op == OpReconnect || op == OpConnectSaved || op == OpAutoRound;
    if (s.cancel && shows_result) r = PosNetResultCancelled;

    uint32_t local = 0;
    const bool time_valid = pos_status_local_time(&local);
    const uint32_t done_ms = pos_svc_millis();
    lock();
    if (shows_result) s.st.last_result = r;
    // M3 §2.3: every good connect makes a sync due now (it runs only with ntp_auto on);
    // every sync attempt, automatic or manual, sets the next one.
    if (connect_op && r == PosNetResultOk) pos_net_sched_connected(&s.sched, done_ms);
    if (connect_op) status_ssid_locked();
    if (op == OpSync) pos_net_sched_done(&s.sched, done_ms, r, time_valid);
    s.st.activity = PosNetIdle;
    s.busy = false;
    unlock();
    pos_desktop_post_sys(PosSysEventNet);
    return 0;
}

static esp_err_t start_op(Op op, const char* ssid, const char* key_val) {
    if (!s.inited) return ESP_ERR_INVALID_STATE;
    lock();
    const bool available = s.st.available;
    const bool busy = s.busy;
    if ((!available && op != OpDisconnect && op != OpDropCleanup) || busy) {
        unlock();
        return busy ? ESP_ERR_NOT_FINISHED : ESP_ERR_INVALID_STATE;
    }
    s.busy = true;
    unlock();
    // The previous worker has finished (busy was false): release its handle.
    if (s.thread != NULL) {
        (void)pos_thread_join(s.thread, POS_FOREVER, NULL);
        pos_thread_free(s.thread);
        s.thread = NULL;
    }
    s.op = op;
    s.cancel = false;
    s.link_dropped = false;
    xEventGroupClearBits(s.bits, BIT_CANCEL);
    pos_utf8_copy(s.ssid, sizeof(s.ssid), ssid != NULL ? ssid : "");
    wipe(s.key_buf, sizeof(s.key_buf));
    if (key_val != NULL) memcpy(s.key_buf, key_val, strnlen(key_val, POS_NET_PASS_MAX));
    const PosThreadConfig cfg = {
        .name = "net",
        .stack_size = 6144,
        .priority = PosPriorityNormal,
        .core = 0,
        .app_id = POS_APP_NONE,
    };
    s.thread = pos_thread_start(&cfg, worker, NULL);
    if (s.thread == NULL) {
        wipe(s.key_buf, sizeof(s.key_buf));
        lock();
        s.busy = false;
        unlock();
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

/* ---- Internal API ---- */

void pos_net_init(void) {
    if (s.inited) return;
    s.lock = pos_mutex_alloc();
    s.bits = xEventGroupCreate();
    if (s.lock == NULL || s.bits == NULL) {
        ESP_LOGE(TAG, "M2: net init: no memory");
        return;
    }
    const esp_err_t err = nvs_flash_init();
    s.nvs_ok = err == ESP_OK;
    s.st.available = s.nvs_ok;
    if (!s.nvs_ok) {
        // Never erased (spec §2): the partition may hold the official firmware's data.
        s.st.last_result = PosNetResultStorage;
        pos_evlog("net unavailable: nvs %s", esp_err_to_name(err));
    } else {
        nvs_load_saved();
        status_ssid_locked();   // not started yet: no other thread
    }
    s.boot_ms = pos_svc_millis();
    pos_net_sched_init(&s.sched, s.boot_ms);
    pos_net_auto_kick(&s.autoc, s.boot_ms, BOOT_CONNECT_DELAY_MS);   // spec §5: one round after boot
    s.wifi_auto_last = pos_setting_get(PosSettingWifiAuto) != 0u;
    s.inited = true;
    pos_evlog("net init available=%d saved=%d", s.st.available ? 1 : 0, (int)s.order.n);
}

void pos_net_poll(void) {
    if (!s.inited) return;
    if (s.link_dropped && !s.busy) {
        s.link_dropped = false;
        lock();
        s.st.connected = false;
        unlock();
        pos_desktop_post_sys(PosSysEventNet);
        (void)start_op(OpDropCleanup, NULL, NULL);
        pos_net_auto_kick(&s.autoc, pos_svc_millis(), 0);   // spec §5: a round after a link drop
        return;
    }
    const uint32_t now = pos_svc_millis();
    // Spec §5 auto-connect. wifi_auto is read every poll (the settings load after
    // pos_net_init); switching it on starts a new series of rounds.
    const bool wifi_auto = pos_setting_get(PosSettingWifiAuto) != 0u;
    if ((wifi_auto && !s.wifi_auto_last) || s.kick_pending) {
        s.kick_pending = false;
        pos_net_auto_kick(&s.autoc, now, 0);
    }
    s.wifi_auto_last = wifi_auto;
    if (!s.busy && !s.locked && pos_net_auto_due(&s.autoc, now)) {
        lock();
        const bool connected = s.st.connected;
        const bool ok = pos_net_auto_connect_ok(wifi_auto, s.st.available, s.st.configured, s.st.connected,
                                                s.user_disconnected);
        unlock();
        if (connected) {
            pos_net_auto_stop(&s.autoc);
        } else {
            pos_net_auto_round_done(&s.autoc, now);
            // Not while an app runs: Wi-Fi needs internal RAM the app may be using (as in M2.2).
            if (ok && !pos_loader_running() && start_op(OpAutoRound, NULL, NULL) == ESP_OK) return;
        }
    }
    lock();
    const bool sync_due = pos_net_auto_sync_due(&s.sched, now, pos_setting_get(PosSettingTimeAutoSync) != 0u,
                                                s.st.available && s.st.connected && s.wifi_on, s.busy);
    unlock();
    if (sync_due) {
        // M3 §2.3: right after a connect, then every 6 h while connected.
        ESP_LOGI(TAG, "M3: automatic time sync");
        if (start_op(OpSync, NULL, NULL) != ESP_OK) {
            lock();
            pos_net_sched_done(&s.sched, now, PosNetResultError, true);  // try again in 6 h, not every poll
            unlock();
        }
        return;
    }
    if (!s.busy && s.wifi_on && s.st.connected && pos_ms_elapsed(now, s.last_rssi_ms, 30000u)) {
        s.last_rssi_ms = now;
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            lock();
            const PosNetSignal old_sig = pos_net_signal(s.st.rssi);
            const PosNetSignal new_sig = pos_net_signal(ap.rssi);
            const bool first_rssi = s.st.rssi == 0;
            s.st.rssi = ap.rssi;
            unlock();
            if (first_rssi || old_sig != new_sig) pos_desktop_post_sys(PosSysEventNet);
        }
    }
}

void pos_net_stop(uint32_t timeout_ms) {
    if (!s.inited) return;
    s.locked = true;   // no auto-connect until pos_net_on_wake()
    if (s.busy) {
        s.cancel = true;
        xEventGroupSetBits(s.bits, BIT_CANCEL);
        const uint32_t t0 = pos_svc_millis();
        while (s.busy && !pos_ms_elapsed(pos_svc_millis(), t0, timeout_ms)) vTaskDelay(pdMS_TO_TICKS(20));
        if (s.busy) ESP_LOGW(TAG, "M2: net stop: worker still busy after %u ms", (unsigned)timeout_ms);
    }
    if (!s.busy && s.wifi_on) {
        lock();
        s.busy = true;
        unlock();
        if (s.thread != NULL) {
            (void)pos_thread_join(s.thread, POS_FOREVER, NULL);
            pos_thread_free(s.thread);
            s.thread = NULL;
        }
        wifi_down();
        lock();
        s.st.activity = PosNetIdle;
        s.busy = false;
        unlock();
        pos_desktop_post_sys(PosSysEventNet);
    }
}

void pos_net_on_wake(void) {
    if (!s.inited) return;
    s.locked = false;
    // Spec §5: a round at once after waking (pos_net_poll checks wifi_auto and the rest).
    pos_net_auto_kick(&s.autoc, pos_svc_millis(), 0);
}

/* ---- pos_services.h ---- */

void pos_net_status(PosNetStatus* out) {
    if (out == NULL) return;
    memset(out, 0, sizeof(*out));
    if (!s.inited) return;
    lock();
    *out = s.st;
    unlock();
}

esp_err_t pos_net_scan_start(void) { return start_op(OpScan, NULL, NULL); }

int pos_net_scan_results(PosNetAp* out, int max) {
    if (out == NULL || max <= 0 || !s.inited) return 0;
    lock();
    const int n = s.scan_n < max ? s.scan_n : max;
    memcpy(out, s.scan, sizeof(PosNetAp) * (size_t)n);
    mark_saved_locked(out, n);
    unlock();
    return n;
}

esp_err_t pos_net_connect_start(const char* ssid, const char* password) {
    if (ssid == NULL || ssid[0] == '\0' || strlen(ssid) > POS_NET_SSID_MAX) return ESP_ERR_INVALID_ARG;
    if (password == NULL || strlen(password) > POS_NET_PASS_MAX) return ESP_ERR_INVALID_ARG;
    return start_op(OpConnect, ssid, password);
}

esp_err_t pos_net_reconnect_start(void) {
    if (!s.inited) return ESP_ERR_INVALID_STATE;
    lock();
    const bool available = s.st.available;
    const bool configured = s.st.configured;
    char ssid[POS_NET_SSID_MAX + 1];
    pos_utf8_copy(ssid, sizeof(ssid), s.st.ssid);
    unlock();
    if (!available) return ESP_ERR_INVALID_STATE;
    if (!configured) return ESP_ERR_NOT_FOUND;
    return start_op(OpReconnect, ssid, NULL);   // the strongest saved network in range
}

esp_err_t pos_net_disconnect(void) {
    if (!s.inited) return ESP_ERR_INVALID_STATE;
    lock();
    const bool busy = s.busy;
    const bool active = s.wifi_on || s.st.connected;
    unlock();
    if (busy) return ESP_ERR_NOT_FINISHED;
    s.user_disconnected = true;
    if (!active) return ESP_OK;
    return start_op(OpDisconnect, NULL, NULL);
}

esp_err_t pos_net_sync_start(void) {
    if (!s.inited) return ESP_ERR_INVALID_STATE;
    lock();
    const bool ok = s.st.available && s.st.connected && s.wifi_on;
    unlock();
    if (!ok) return ESP_ERR_INVALID_STATE;
    return start_op(OpSync, NULL, NULL);
}

esp_err_t pos_net_forget(void) {
    if (!s.inited || !s.nvs_ok) return ESP_ERR_INVALID_STATE;
    char ssid[POS_NET_SSID_MAX + 1];
    lock();
    pos_utf8_copy(ssid, sizeof(ssid), s.st.ssid);
    unlock();
    if (ssid[0] == '\0') return ESP_OK;
    return pos_net_forget_ssid(ssid);
}

int pos_net_saved_list(char ssids[][POS_NET_SSID_MAX + 1], int max) {
    if (ssids == NULL || max <= 0 || !s.inited) return 0;
    lock();
    int n = 0;
    for (int i = 0; i < s.order.n && n < max; i++) {
        pos_utf8_copy(ssids[n++], POS_NET_SSID_MAX + 1, s.saved[s.order.slot[i]]);
    }
    unlock();
    return n;
}

esp_err_t pos_net_connect_saved(const char* ssid) {
    if (ssid == NULL || ssid[0] == '\0' || strlen(ssid) > POS_NET_SSID_MAX) return ESP_ERR_INVALID_ARG;
    if (!s.inited) return ESP_ERR_INVALID_STATE;
    lock();
    const bool saved = saved_find_locked(ssid) >= 0;
    unlock();
    if (!saved) return ESP_ERR_NOT_FOUND;
    return start_op(OpConnectSaved, ssid, NULL);
}

esp_err_t pos_net_forget_ssid(const char* ssid) {
    if (ssid == NULL || ssid[0] == '\0') return ESP_ERR_INVALID_ARG;
    if (!s.inited || !s.nvs_ok) return ESP_ERR_INVALID_STATE;
    if (s.busy) return ESP_ERR_NOT_FINISHED;
    lock();
    const int slot = saved_find_locked(ssid);
    const bool current = (s.st.connected || s.wifi_on) && strcmp(s.st.ssid, ssid) == 0;
    unlock();
    if (slot < 0) return ESP_ERR_NOT_FOUND;
    if (current && s.wifi_on) {
        lock();
        s.busy = true;
        unlock();
        if (s.thread != NULL) {
            (void)pos_thread_join(s.thread, POS_FOREVER, NULL);
            pos_thread_free(s.thread);
            s.thread = NULL;
        }
        wifi_down();
        lock();
        s.busy = false;
        unlock();
    }
    lock();
    PosNetOrder o = s.order;
    unlock();
    pos_net_order_remove(&o, slot);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        // Only this network's keys; a missing key is fine.
        char k[16];
        slot_key(k, sizeof(k), 's', slot);
        esp_err_t e1 = nvs_erase_key(h, k);
        slot_key(k, sizeof(k), 'p', slot);
        esp_err_t e2 = nvs_erase_key(h, k);
        if (e1 == ESP_ERR_NVS_NOT_FOUND) e1 = ESP_OK;
        if (e2 == ESP_ERR_NVS_NOT_FOUND) e2 = ESP_OK;
        err = e1 != ESP_OK ? e1 : e2;
        if (err == ESP_OK) err = nvs_write_order(h, &o);
        // The M2.2 entry of the same network goes too: "forget" must not leave its password.
        char old[POS_NET_SSID_MAX + 1] = "";
        size_t len = sizeof(old);
        if (err == ESP_OK && nvs_get_str(h, NVS_KEY_SSID, old, &len) == ESP_OK && strcmp(old, ssid) == 0) {
            (void)nvs_erase_key(h, NVS_KEY_SSID);
            (void)nvs_erase_key(h, NVS_KEY_CREDS);
        }
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) return err;
    lock();
    s.order = o;
    s.saved[slot][0] = '\0';
    if (current) s.st.connected = false;
    status_ssid_locked();
    unlock();
    pos_evlog("net forgotten ssid=%s", ssid);
    // Another saved network may be in range (pos_net_poll checks the rules).
    if (current) s.kick_pending = true;
    pos_desktop_post_sys(PosSysEventNet);
    return ESP_OK;
}

esp_err_t pos_time_set_local(uint32_t local_unix) {
    if (local_unix < TIME_MIN_UTC + UTC_OFFSET_SEC) return ESP_ERR_INVALID_ARG;
    const uint32_t utc = local_unix - UTC_OFFSET_SEC;
    const esp_err_t err = pos_hal_rtc_set(utc);
    if (err != ESP_OK) {
        pos_evlog("time set failed %s", esp_err_to_name(err));
        return err;
    }
    pos_status_sync_clock();
    pos_evlog("time set manual");
    pos_desktop_post_sys(PosSysEventMinute);
    return ESP_OK;
}
