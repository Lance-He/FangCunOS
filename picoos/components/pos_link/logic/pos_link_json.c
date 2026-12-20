#include "pos_link_json.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

void pos_link_json_init(PosLinkJson* j, PosLinkRealloc grow) {
    memset(j, 0, sizeof(*j));
    j->grow = grow;
}

void pos_link_json_free(PosLinkJson* j) {
    if (j->p != NULL && j->grow != NULL) j->grow(j->p, 0);
    j->p = NULL;
    j->len = j->cap = 0;
}

const char* pos_link_json_text(const PosLinkJson* j) {
    if (j->oom) return NULL;
    return j->p != NULL ? j->p : "";
}

static void put(PosLinkJson* j, const char* s, size_t n) {
    if (j->oom) return;
    if (j->len + n + 1 > j->cap) {
        size_t cap = j->cap != 0 ? j->cap : 256;
        while (j->len + n + 1 > cap) cap *= 2;
        char* p = j->grow != NULL ? (char*)j->grow(j->p, cap) : NULL;
        if (p == NULL) {
            j->oom = true;
            return;
        }
        j->p = p;
        j->cap = cap;
    }
    memcpy(j->p + j->len, s, n);
    j->len += n;
    j->p[j->len] = '\0';
}

static void puts_(PosLinkJson* j, const char* s) { put(j, s, strlen(s)); }

static void pre_value(PosLinkJson* j) {
    if (j->after_key) {
        j->after_key = false;
    } else if (j->comma) {
        put(j, ",", 1);
    }
}

void pos_link_json_obj_begin(PosLinkJson* j) {
    pre_value(j);
    put(j, "{", 1);
    j->comma = false;
}

void pos_link_json_obj_end(PosLinkJson* j) {
    put(j, "}", 1);
    j->comma = true;
}

void pos_link_json_arr_begin(PosLinkJson* j) {
    pre_value(j);
    put(j, "[", 1);
    j->comma = false;
}

void pos_link_json_arr_end(PosLinkJson* j) {
    put(j, "]", 1);
    j->comma = true;
}

static void escaped(PosLinkJson* j, const char* s, size_t n) {
    put(j, "\"", 1);
    const uint8_t* p = (const uint8_t*)s;
    size_t i = 0;
    size_t start = 0;  // run of bytes copied as they are
    while (i < n) {
        const uint8_t c = p[i];
        size_t len = 0;  // valid sequence length; 0 = needs escaping / replacing
        if (c >= 0x20 && c < 0x80 && c != '"' && c != '\\') {
            len = 1;
        } else if (c >= 0xC2 && c <= 0xDF) {
            if (i + 1 < n && (p[i + 1] & 0xC0) == 0x80) len = 2;
        } else if (c >= 0xE0 && c <= 0xEF) {
            if (i + 2 < n && (p[i + 1] & 0xC0) == 0x80 && (p[i + 2] & 0xC0) == 0x80) {
                const bool overlong = c == 0xE0 && p[i + 1] < 0xA0;
                const bool surrogate = c == 0xED && p[i + 1] >= 0xA0;
                if (!overlong && !surrogate) len = 3;
            }
        } else if (c >= 0xF0 && c <= 0xF4) {
            if (i + 3 < n && (p[i + 1] & 0xC0) == 0x80 && (p[i + 2] & 0xC0) == 0x80 && (p[i + 3] & 0xC0) == 0x80) {
                const bool overlong = c == 0xF0 && p[i + 1] < 0x90;
                const bool too_big = c == 0xF4 && p[i + 1] >= 0x90;
                if (!overlong && !too_big) len = 4;
            }
        }
        if (len > 0) {
            i += len;
            continue;
        }
        put(j, s + start, i - start);
        char esc[8];
        switch (c) {
            case '"': puts_(j, "\\\""); break;
            case '\\': puts_(j, "\\\\"); break;
            case '\n': puts_(j, "\\n"); break;
            case '\r': puts_(j, "\\r"); break;
            case '\t': puts_(j, "\\t"); break;
            default:
                if (c < 0x20) {
                    snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)c);
                    puts_(j, esc);
                } else {
                    puts_(j, "\xEF\xBF\xBD");  // U+FFFD for a broken sequence
                }
                break;
        }
        i++;
        start = i;
    }
    put(j, s + start, n - start);
    put(j, "\"", 1);
}

void pos_link_json_key(PosLinkJson* j, const char* key) {
    if (j->comma) put(j, ",", 1);
    escaped(j, key, strlen(key));
    put(j, ":", 1);
    j->after_key = true;
}

void pos_link_json_strn(PosLinkJson* j, const char* s, size_t n) {
    pre_value(j);
    escaped(j, s, n);
    j->comma = true;
}

void pos_link_json_str(PosLinkJson* j, const char* s) {
    if (s == NULL) {
        pos_link_json_null(j);
        return;
    }
    pos_link_json_strn(j, s, strlen(s));
}

void pos_link_json_u64(PosLinkJson* j, uint64_t v) {
    char b[24];
    snprintf(b, sizeof(b), "%" PRIu64, v);
    pre_value(j);
    puts_(j, b);
    j->comma = true;
}

void pos_link_json_i64(PosLinkJson* j, int64_t v) {
    char b[24];
    snprintf(b, sizeof(b), "%" PRId64, v);
    pre_value(j);
    puts_(j, b);
    j->comma = true;
}

void pos_link_json_bool(PosLinkJson* j, bool v) {
    pre_value(j);
    puts_(j, v ? "true" : "false");
    j->comma = true;
}

void pos_link_json_null(PosLinkJson* j) {
    pre_value(j);
    puts_(j, "null");
    j->comma = true;
}

/* ---- errors ---- */

static const struct {
    int status;
    const char* code;
    const char* text;
} k_errs[PosLinkErrCount] = {
    [PosLinkErrBadRequest] = { 400, "bad_request", "请求格式不对" },
    [PosLinkErrUnauthorized] = { 401, "unauthorized", "未配对或令牌无效" },
    [PosLinkErrDeclined] = { 403, "declined", "已被拒绝" },
    [PosLinkErrNotFound] = { 404, "not_found", "资源不存在" },
    [PosLinkErrBusy] = { 409, "busy", "设备正忙" },
    [PosLinkErrLocked] = { 409, "locked", "设备已锁屏" },
    [PosLinkErrExpired] = { 410, "expired", "会话已过期" },
    [PosLinkErrTooLarge] = { 413, "too_large", "内容太大" },
    [PosLinkErrInvalid] = { 422, "invalid", "内容校验失败" },
    [PosLinkErrRateLimited] = { 429, "rate_limited", "请求太频繁" },
    [PosLinkErrInternal] = { 500, "internal", "设备内部错误" },
    [PosLinkErrNoCard] = { 503, "no_card", "没有存储卡" },
};

int pos_link_err_status(PosLinkErr e) { return (unsigned)e < PosLinkErrCount ? k_errs[e].status : 500; }
const char* pos_link_err_code(PosLinkErr e) {
    return (unsigned)e < PosLinkErrCount ? k_errs[e].code : "internal";
}
const char* pos_link_err_text(PosLinkErr e) {
    return (unsigned)e < PosLinkErrCount ? k_errs[e].text : k_errs[PosLinkErrInternal].text;
}

void pos_link_json_error(PosLinkJson* j, PosLinkErr e, const char* message) {
    pos_link_json_obj_begin(j);
    pos_link_json_key(j, "ok");
    pos_link_json_bool(j, false);
    pos_link_json_key(j, "error");
    pos_link_json_str(j, pos_link_err_code(e));
    pos_link_json_key(j, "message");
    pos_link_json_str(j, message != NULL && message[0] != '\0' ? message : pos_link_err_text(e));
    pos_link_json_obj_end(j);
}

void pos_link_json_ok(PosLinkJson* j) {
    pos_link_json_obj_begin(j);
    pos_link_json_key(j, "ok");
    pos_link_json_bool(j, true);
    pos_link_json_obj_end(j);
}

/* ---- hello ---- */

void pos_link_json_hello(PosLinkJson* j, const PosLinkHello* h, bool with_ok, bool paired) {
    pos_link_json_obj_begin(j);
    if (with_ok) {
        pos_link_json_key(j, "ok");
        pos_link_json_bool(j, true);
    }
    pos_link_json_key(j, "proto");
    pos_link_json_u64(j, 1);
    pos_link_json_key(j, "os");
    pos_link_json_str(j, "PicoOS");
    pos_link_json_key(j, "os_version");
    pos_link_json_str(j, h->os_version);
    pos_link_json_key(j, "build");
    pos_link_json_str(j, h->build);
    pos_link_json_key(j, "device_id");
    pos_link_json_str(j, h->device_id);
    pos_link_json_key(j, "name");
    pos_link_json_str(j, h->name);
    pos_link_json_key(j, "model");
    pos_link_json_str(j, h->model);
    pos_link_json_key(j, "port");
    pos_link_json_u64(j, h->port);
    pos_link_json_key(j, "paired");
    pos_link_json_bool(j, paired);
    pos_link_json_obj_end(j);
}

void pos_link_device_ids(const uint8_t mac[6], char device_id[13], char name[10]) {
    static const char k_lower[] = "0123456789abcdef";
    static const char k_upper[] = "0123456789ABCDEF";
    for (int i = 0; i < 6; i++) {
        device_id[2 * i] = k_lower[mac[i] >> 4];
        device_id[2 * i + 1] = k_lower[mac[i] & 0x0F];
    }
    device_id[12] = '\0';
    memcpy(name, "Pico-", 5);
    name[5] = k_upper[mac[4] >> 4];
    name[6] = k_upper[mac[4] & 0x0F];
    name[7] = k_upper[mac[5] >> 4];
    name[8] = k_upper[mac[5] & 0x0F];
    name[9] = '\0';
}

/* ---- info ---- */

const char* pos_link_reset_reason_name(int reason) {
    static const char* const k_names[] = {
        "unknown", "poweron", "ext",      "sw",   "panic", "int_wdt", "task_wdt",   "wdt",
        "deepsleep", "brownout", "sdio", "usb", "jtag",  "efuse",   "pwr_glitch", "cpu_lockup",
    };
    if (reason < 0 || reason >= (int)(sizeof(k_names) / sizeof(k_names[0]))) return "unknown";
    return k_names[reason];
}

static void kv_str(PosLinkJson* j, const char* k, const char* v) {
    pos_link_json_key(j, k);
    pos_link_json_str(j, v);
}

static void kv_u64(PosLinkJson* j, const char* k, uint64_t v) {
    pos_link_json_key(j, k);
    pos_link_json_u64(j, v);
}

static void kv_bool(PosLinkJson* j, const char* k, bool v) {
    pos_link_json_key(j, k);
    pos_link_json_bool(j, v);
}

static void kv_null(PosLinkJson* j, const char* k) {
    pos_link_json_key(j, k);
    pos_link_json_null(j);
}

void pos_link_json_info(PosLinkJson* j, const PosLinkInfo* in) {
    pos_link_json_obj_begin(j);
    kv_bool(j, "ok", true);
    kv_str(j, "os_version", in->os_version);
    kv_str(j, "build", in->build);
    kv_str(j, "api", in->api);
    kv_str(j, "idf", in->idf);
    kv_str(j, "partition", in->partition);
    kv_u64(j, "ota_slots", in->ota_slots > 0 ? (uint64_t)in->ota_slots : 0u);
    kv_u64(j, "uptime_s", in->uptime_s);
    kv_str(j, "reset_reason", in->reset_reason);
    kv_bool(j, "rolled_back", in->rolled_back);

    pos_link_json_key(j, "mem");
    pos_link_json_obj_begin(j);
    kv_u64(j, "internal_free", in->internal_free);
    kv_u64(j, "internal_min", in->internal_min);
    kv_u64(j, "psram_free", in->psram_free);
    kv_u64(j, "psram_min", in->psram_min);
    pos_link_json_obj_end(j);

    pos_link_json_key(j, "battery");
    pos_link_json_obj_begin(j);
    kv_bool(j, "valid", in->battery_valid);
    if (in->battery_valid) {
        kv_u64(j, "percent", in->battery_percent);
        kv_bool(j, "charging", in->charging);
        kv_bool(j, "full", in->charge_full);
    } else {
        kv_null(j, "percent");
        kv_null(j, "charging");
        kv_null(j, "full");
    }
    pos_link_json_obj_end(j);

    pos_link_json_key(j, "card");
    pos_link_json_obj_begin(j);
    kv_bool(j, "present", in->card_present);
    kv_bool(j, "mounted", in->card_mounted);
    if (in->card_detail) {
        kv_u64(j, "total", in->card_total);
        kv_u64(j, "free", in->card_free);
        kv_u64(j, "apps_bytes", in->apps_bytes);
    } else {
        kv_null(j, "total");
        kv_null(j, "free");
        kv_null(j, "apps_bytes");
    }
    pos_link_json_obj_end(j);

    pos_link_json_key(j, "net");
    pos_link_json_obj_begin(j);
    kv_str(j, "ssid", in->ssid);
    pos_link_json_key(j, "rssi");
    if (in->rssi_valid) {
        pos_link_json_i64(j, in->rssi);
    } else {
        pos_link_json_null(j);
    }
    kv_str(j, "ip", in->ip);
    pos_link_json_obj_end(j);

    pos_link_json_key(j, "time");
    pos_link_json_obj_begin(j);
    kv_bool(j, "valid", in->time_valid);
    if (in->time_valid) {
        kv_u64(j, "local_unix", in->local_unix);
    } else {
        kv_null(j, "local_unix");
    }
    pos_link_json_obj_end(j);

    pos_link_json_key(j, "screen");
    pos_link_json_obj_begin(j);
    kv_u64(j, "w", in->screen_w);
    kv_u64(j, "h", in->screen_h);
    kv_bool(j, "locked", in->locked);
    kv_str(j, "app", in->app);
    pos_link_json_obj_end(j);

    pos_link_json_key(j, "settings");
    pos_link_json_obj_begin(j);
    kv_u64(j, "sound", in->set_sound);
    kv_u64(j, "key_click", in->set_key_click);
    kv_u64(j, "lock_sec", in->set_lock_sec);
    kv_u64(j, "link", in->set_link);
    pos_link_json_obj_end(j);

    pos_link_json_obj_end(j);
}

/* ---- logs ---- */

void pos_link_json_log_line(PosLinkJson* j, const PosLinkLogView* l) {
    char level[2] = { '?', '\0' };
    if (l->level == 'E' || l->level == 'W' || l->level == 'I' || l->level == 'D' || l->level == 'V') {
        level[0] = l->level;
    }
    pos_link_json_obj_begin(j);
    kv_u64(j, "seq", l->seq);
    kv_u64(j, "ms", l->ms);
    kv_str(j, "level", level);
    kv_str(j, "tag", l->tag != NULL ? l->tag : "");
    kv_str(j, "text", l->text != NULL ? l->text : "");
    pos_link_json_obj_end(j);
}

void pos_link_json_logs(PosLinkJson* j, const PosLinkLogView* lines, int count, uint32_t next, uint32_t dropped) {
    pos_link_json_obj_begin(j);
    kv_bool(j, "ok", true);
    kv_u64(j, "next", next);
    kv_u64(j, "dropped", dropped);
    pos_link_json_key(j, "lines");
    pos_link_json_arr_begin(j);
    for (int i = 0; i < count; i++) pos_link_json_log_line(j, &lines[i]);
    pos_link_json_arr_end(j);
    pos_link_json_obj_end(j);
}

/* ---- apps ---- */

void pos_link_json_apps_begin(PosLinkJson* j, const char* running) {
    pos_link_json_obj_begin(j);
    kv_bool(j, "ok", true);
    kv_str(j, "running", running);
    pos_link_json_key(j, "apps");
    pos_link_json_arr_begin(j);
}

void pos_link_json_app(PosLinkJson* j, const PosLinkAppView* a) {
    pos_link_json_obj_begin(j);
    kv_str(j, "dir", a->dir);
    kv_str(j, "id", a->id);
    kv_str(j, "name", a->name);
    kv_str(j, "version", a->version);
    kv_bool(j, "runnable", a->runnable);
    kv_str(j, "reason", a->reason != NULL ? a->reason : "");
    kv_bool(j, "has_icon", a->has_icon);
    kv_u64(j, "bytes", a->bytes);
    kv_bool(j, "disabled", a->disabled);
    kv_u64(j, "crashes", a->crashes);
    kv_bool(j, "has_data", a->has_data);
    pos_link_json_obj_end(j);
}

void pos_link_json_apps_end(PosLinkJson* j) {
    pos_link_json_arr_end(j);
    pos_link_json_obj_end(j);
}

bool pos_link_app_result(int result, PosLinkErr* err) {
    PosLinkErr e;
    switch (result) {
        case 0: return true;
        case 1: e = PosLinkErrNotFound; break;
        case 2: e = PosLinkErrLocked; break;
        case 3: e = PosLinkErrBusy; break;
        case 4:
        case 5: e = PosLinkErrInvalid; break;
        default: e = PosLinkErrInternal; break;
    }
    if (err != NULL) *err = e;
    return false;
}
