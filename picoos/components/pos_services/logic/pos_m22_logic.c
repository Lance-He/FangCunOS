/*
 * Pure logic of the M2.2 services. See pos_m22_logic.h.
 */
#include "pos_m22_logic.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pos_svc_util.h"

/* ---- System information ---- */

const char* pos_reset_reason_text(int reason, char* buf, size_t size) {
    if (buf == NULL || size == 0) return buf;
    const char* text = NULL;
    switch (reason) {
        case POS_RST_POWERON: text = "上电"; break;
        case POS_RST_SW: text = "软件重启"; break;
        case POS_RST_PANIC: text = "崩溃后重启"; break;
        case POS_RST_INT_WDT:
        case POS_RST_TASK_WDT:
        case POS_RST_WDT: text = "看门狗"; break;
        case POS_RST_USB:
        case POS_RST_JTAG: text = "烧录后复位"; break;
        case POS_RST_DEEPSLEEP: text = "唤醒"; break;
        default: break;
    }
    if (text != NULL) {
        pos_utf8_copy(buf, size, text);
    } else {
        snprintf(buf, size, "其它（%d）", reason);
    }
    return buf;
}

uint8_t pos_cpu_load_pct(uint64_t idle_delta, uint64_t wall_delta) {
    if (wall_delta == 0) return 0;
    if (idle_delta >= wall_delta) return 0;
    const uint64_t busy = wall_delta - idle_delta;
    return (uint8_t)((busy * 100u + wall_delta / 2u) / wall_delta);
}

const char* pos_build_text(const char* date, const char* time, char* buf, size_t size) {
    if (buf == NULL || size == 0) return buf;
    buf[0] = '\0';
    if (date == NULL || time == NULL) return buf;
    // "Dec  5 2026" -> "Dec 5 2026"; "20:30:12" -> "20:30".
    char d[16];
    size_t j = 0;
    for (size_t i = 0; date[i] != '\0' && j + 1 < sizeof(d); i++) {
        if (date[i] == ' ' && j > 0 && d[j - 1] == ' ') continue;
        d[j++] = date[i];
    }
    d[j] = '\0';
    const size_t tl = strlen(time) >= 5 ? 5 : strlen(time);
    snprintf(buf, size, "%s %.*s", d, (int)tl, time);
    return buf;
}

bool pos_sys_healthy_eval(const PosHealthInputs* in) {
    if (in == NULL) return false;
    return in->display_ok && in->touch_ok && in->pmu_ok && in->imu_ok && in->guard_ok && in->guard_sealed &&
           in->i2c_total > 0 && in->i2c_online == in->i2c_total;
}

uint32_t pos_app_image_len(uint32_t after_segments, bool hash_appended) {
    const uint32_t with_checksum = (after_segments + 1u + 15u) & ~15u;
    return with_checksum + (hash_appended ? 32u : 0u);
}

/* ---- TF card ---- */

uint8_t pos_fat_bits(int fatfs_type) {
    switch (fatfs_type) {
        case 1: return 12;
        case 2: return 16;
        case 3: return 32;
        default: return 0;
    }
}

uint32_t pos_speed_kib_s(uint64_t bytes, uint64_t us) {
    if (us == 0) return 0;
    // bytes / 1024 per us / 1e6 ; computed as bytes * 1e6 / 1024 / us without overflow
    // for any realistic size (bytes < 2^44).
    const uint64_t v = (bytes * 1000000u / 1024u) / us;
    return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v;
}

uint8_t pos_speed_pattern(uint32_t off) {
    // Sector number mixed with the offset inside the sector.
    const uint32_t sector = off >> 9;
    return (uint8_t)((off * 31u) ^ (sector * 0x9Du) ^ (sector >> 8));
}

void pos_speed_fill(uint8_t* buf, size_t len, uint32_t off) {
    for (size_t i = 0; i < len; i++) buf[i] = pos_speed_pattern(off + (uint32_t)i);
}

bool pos_speed_check(const uint8_t* buf, size_t len, uint32_t off) {
    for (size_t i = 0; i < len; i++) {
        if (buf[i] != pos_speed_pattern(off + (uint32_t)i)) return false;
    }
    return true;
}

/* ---- Wi-Fi ---- */

static int compare_ap(const void* a, const void* b) {
    const PosNetAp* x = a;
    const PosNetAp* y = b;
    if (x->rssi != y->rssi) return x->rssi > y->rssi ? -1 : 1;
    return strcmp(x->ssid, y->ssid);
}

int pos_net_merge_scan(const PosNetRawAp* raw, int n, PosNetAp* out, int max) {
    if (raw == NULL || out == NULL || n <= 0 || max <= 0) return 0;
    if (max > POS_NET_SCAN_MAX) max = POS_NET_SCAN_MAX;
    // Merge into a temporary list of every distinct name, then sort and cut, so the
    // strongest networks survive even when there are more than `max` names.
    PosNetAp* all = calloc((size_t)n, sizeof(PosNetAp));
    if (all == NULL) return 0;
    int count = 0;
    for (int i = 0; i < n; i++) {
        char name[POS_NET_SSID_MAX + 1];
        memcpy(name, raw[i].ssid, POS_NET_SSID_MAX);
        name[POS_NET_SSID_MAX] = '\0';
        if (name[0] == '\0') continue;  // hidden network
        int k = 0;
        while (k < count && strcmp(all[k].ssid, name) != 0) k++;
        if (k == count) {
            memcpy(all[k].ssid, name, sizeof(all[k].ssid));
            all[k].rssi = raw[i].rssi;
            all[k].secured = raw[i].secured;
            count++;
        } else if (raw[i].rssi > all[k].rssi) {
            all[k].rssi = raw[i].rssi;
            all[k].secured = raw[i].secured;
        }
    }
    qsort(all, (size_t)count, sizeof(PosNetAp), compare_ap);
    if (count > max) count = max;
    memcpy(out, all, sizeof(PosNetAp) * (size_t)count);
    free(all);
    return count;
}

PosNetSignal pos_net_signal(int rssi) {
    if (rssi >= -60) return PosNetSignalStrong;
    if (rssi >= -75) return PosNetSignalMedium;
    return PosNetSignalWeak;
}

int pos_net_signal_bars(int rssi) {
    switch (pos_net_signal(rssi)) {
        case PosNetSignalStrong: return 4;
        case PosNetSignalMedium: return rssi >= -67 ? 3 : 2;
        default: return 1;
    }
}

PosNetResult pos_net_connect_failure(int disconnect_reason, bool associated) {
    switch (disconnect_reason) {
        case POS_WIFI_REASON_NO_AP_FOUND:
        case POS_WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case POS_WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        case POS_WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
            return PosNetResultNotFound;
        case POS_WIFI_REASON_AUTH_FAIL:
        case POS_WIFI_REASON_AUTH_EXPIRE:
        case POS_WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case POS_WIFI_REASON_HANDSHAKE_TIMEOUT:
        case POS_WIFI_REASON_MIC_FAILURE:
            return PosNetResultAuthFailed;
        default:
            break;
    }
    // Connected to the AP but DHCP never answered.
    if (associated) return PosNetResultNoIp;
    return PosNetResultError;
}

/* ---- Schedule ---- */

void pos_net_sched_init(PosNetSched* s, uint32_t now_ms) { s->due_ms = now_ms + POS_NET_SYNC_FIRST_MS; }

bool pos_net_sched_due(const PosNetSched* s, uint32_t now_ms, bool configured, bool busy) {
    if (!configured || busy) return false;
    return (int32_t)(now_ms - s->due_ms) >= 0;
}

void pos_net_sched_done(PosNetSched* s, uint32_t now_ms, PosNetResult result, bool time_valid) {
    uint32_t delay;
    if (result == PosNetResultOk) {
        delay = POS_NET_SYNC_PERIOD_MS;
    } else if (result == PosNetResultCancelled) {
        delay = POS_NET_SYNC_CANCEL_RETRY_MS;
    } else {
        delay = time_valid ? POS_NET_SYNC_PERIOD_MS : POS_NET_SYNC_RETRY_MS;
    }
    s->due_ms = now_ms + delay;
}

void pos_net_sched_connected(PosNetSched* s, uint32_t now_ms) { s->due_ms = now_ms; }

bool pos_net_auto_sync_due(const PosNetSched* s, uint32_t now_ms, bool ntp_auto, bool connected, bool busy) {
    return ntp_auto && pos_net_sched_due(s, now_ms, connected, busy);
}

bool pos_net_auto_connect_ok(bool wifi_auto, bool available, bool configured, bool connected,
                             bool user_disconnected) {
    return wifi_auto && available && configured && !connected && !user_disconnected;
}

/* ---- M3.5 saved networks ---- */

void pos_net_order_parse(const char* text, PosNetOrder* o) {
    o->n = 0;
    if (text == NULL) return;
    for (const char* p = text; *p != '\0' && o->n < POS_NET_SAVED_MAX; p++) {
        if (*p < '0' || *p > '9') continue;
        const int slot = *p - '0';
        if (slot >= POS_NET_SAVED_MAX) continue;
        bool seen = false;
        for (int i = 0; i < o->n; i++) seen = seen || o->slot[i] == slot;
        if (!seen) o->slot[o->n++] = (uint8_t)slot;
    }
}

void pos_net_order_format(const PosNetOrder* o, char* out, size_t size) {
    if (out == NULL || size == 0) return;
    if (o->n == 0) {
        snprintf(out, size, "-");
        return;
    }
    size_t k = 0;
    for (int i = 0; i < o->n && k + 1 < size; i++) out[k++] = (char)('0' + o->slot[i]);
    out[k] = '\0';
}

void pos_net_order_remove(PosNetOrder* o, int slot) {
    int k = 0;
    for (int i = 0; i < o->n; i++) {
        if (o->slot[i] != slot) o->slot[k++] = o->slot[i];
    }
    o->n = (uint8_t)k;
}

void pos_net_order_touch(PosNetOrder* o, int slot) {
    if (slot < 0 || slot >= POS_NET_SAVED_MAX) return;
    pos_net_order_remove(o, slot);
    if (o->n >= POS_NET_SAVED_MAX) o->n = POS_NET_SAVED_MAX - 1;   // cannot happen after remove
    memmove(&o->slot[1], &o->slot[0], o->n);
    o->slot[0] = (uint8_t)slot;
    o->n++;
}

int pos_net_order_slot_for_new(const PosNetOrder* o) {
    for (int slot = 0; slot < POS_NET_SAVED_MAX; slot++) {
        bool used = false;
        for (int i = 0; i < o->n; i++) used = used || o->slot[i] == slot;
        if (!used) return slot;
    }
    return o->slot[o->n - 1];
}

int pos_net_auto_pick(const PosNetAp* aps, int n, int max, int* out) {
    int k = 0;
    for (int i = 0; i < n && k < max; i++) {
        if (aps[i].saved) out[k++] = i;
    }
    return k;
}

int pos_net_auto_saved_count(const PosNetAp* aps, int n) {
    int k = 0;
    for (int i = 0; i < n; i++) k += aps[i].saved ? 1 : 0;
    return k;
}

void pos_net_auto_kick(PosNetAuto* a, uint32_t now_ms, uint32_t delay_ms) {
    a->active = true;
    a->start_ms = now_ms;
    a->due_ms = now_ms + delay_ms;
}

void pos_net_auto_stop(PosNetAuto* a) { a->active = false; }

bool pos_net_auto_due(const PosNetAuto* a, uint32_t now_ms) {
    return a->active && (int32_t)(now_ms - a->due_ms) >= 0;
}

void pos_net_auto_round_done(PosNetAuto* a, uint32_t now_ms) {
    const bool fast = (uint32_t)(now_ms - a->start_ms) < POS_NET_AUTO_FAST_SPAN_MS;
    a->due_ms = now_ms + (fast ? POS_NET_AUTO_FAST_MS : POS_NET_AUTO_SLOW_MS);
}

/* ---- Lock screen timeout ---- */

bool pos_lock_timeout_valid(uint32_t seconds) {
    return seconds == 0u || seconds == 30u || seconds == 60u || seconds == 180u || seconds == 300u ||
           seconds == 600u;
}
