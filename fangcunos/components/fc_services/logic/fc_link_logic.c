/*
 * Pure parts of the FCLink system side (fc_link_logic.h).
 */
#include "fc_link_logic.h"

#include <string.h>

#include "fc_svc_util.h"

/* ---- Log lines ---- */

static bool is_level(char c) { return c == 'E' || c == 'W' || c == 'I' || c == 'D' || c == 'V'; }

// Remove ANSI escape sequences (ESC '[' ... final byte 0x40..0x7E) and control
// characters in place; tabs become spaces. Returns the new length.
static size_t clean(char* s) {
    size_t n = 0;
    for (size_t i = 0; s[i] != '\0'; i++) {
        const unsigned char c = (unsigned char)s[i];
        if (c == 0x1B) {
            if (s[i + 1] == '[') {
                i += 2;
                while (s[i] != '\0' && !((unsigned char)s[i] >= 0x40 && (unsigned char)s[i] <= 0x7E)) i++;
                if (s[i] == '\0') break;
            }
            continue;  // the final byte (or a lone ESC) is dropped as well
        }
        if (c == '\t') {
            s[n++] = ' ';
            continue;
        }
        if (c < 0x20 || c == 0x7F) continue;
        s[n++] = (char)c;
    }
    s[n] = '\0';
    return n;
}

void fc_logline_parse(char* buf, FcLogLine* out) {
    out->level = '?';
    out->tag[0] = '\0';
    out->text[0] = '\0';
    if (buf == NULL) return;
    size_t end = clean(buf);
    // Trailing spaces left by a "\r\n" or a padded line.
    while (end > 0 && buf[end - 1] == ' ') end--;
    buf[end] = '\0';

    const char* text = buf;
    if (end >= 4 && is_level(buf[0]) && buf[1] == ' ' && buf[2] == '(') {
        const char* close = strchr(buf + 3, ')');
        if (close != NULL && close[1] == ' ') {
            const char* tag = close + 2;
            const char* colon = strstr(tag, ": ");
            const char* colon_end = colon != NULL ? colon + 2 : NULL;
            if (colon == NULL && buf[end - 1] == ':') {  // "tag:" with an empty text
                colon = buf + end - 1;
                colon_end = buf + end;
            }
            if (colon != NULL && colon > tag) {
                out->level = buf[0];
                size_t tl = (size_t)(colon - tag);
                if (tl > sizeof(out->tag) - 1) tl = sizeof(out->tag) - 1;
                memcpy(out->tag, tag, tl);
                out->tag[tl] = '\0';
                text = colon_end;
            }
        }
    }
    fc_utf8_copy(out->text, sizeof(out->text), text);
}

/* ---- Log ring ---- */

void fc_logring_reset(FcLogRing* r, FcLogLine* storage, uint32_t cap) {
    r->lines = storage;
    r->cap = storage != NULL ? cap : 0;
    r->next_seq = 1;
}

uint32_t fc_logring_push(FcLogRing* r, const FcLogLine* line) {
    if (r->cap == 0 || line == NULL) return 0;
    const uint32_t seq = r->next_seq++;
    if (r->next_seq == 0) r->next_seq = 1;  // after 4 billion lines; never in practice
    FcLogLine* slot = &r->lines[(seq - 1u) % r->cap];
    *slot = *line;
    slot->seq = seq;
    return seq;
}

uint32_t fc_logring_newest(const FcLogRing* r) { return r->next_seq - 1u; }

int fc_logring_copy(const FcLogRing* r, uint32_t after, FcLogLine* out, int max, uint32_t* dropped) {
    if (dropped != NULL) *dropped = 0;
    if (r->cap == 0 || out == NULL || max <= 0) return 0;
    const uint32_t newest = r->next_seq - 1u;
    if (after >= newest) return 0;
    const uint32_t oldest = newest >= r->cap ? newest - r->cap + 1u : 1u;
    uint32_t first = after + 1u;
    if (first < oldest) {
        if (dropped != NULL) *dropped = oldest - first;
        first = oldest;
    }
    int n = 0;
    for (uint32_t seq = first; seq <= newest && n < max; seq++) out[n++] = r->lines[(seq - 1u) % r->cap];
    return n;
}

/* ---- Device prompts ---- */

void fc_prompt_init(FcPromptState* s) { memset(s, 0, sizeof(*s)); }

// Terminate and replace bytes below 0x20 (and DEL); UTF-8 above 0x7F stays.
static void printable(char* s, size_t size) {
    s[size - 1] = '\0';
    for (size_t i = 0; s[i] != '\0'; i++) {
        if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7F) s[i] = ' ';
    }
}

esp_err_t fc_prompt_show(FcPromptState* s, const FcLinkPrompt* p, bool can_show, uint32_t now_ms) {
    if (p == NULL || p->id == 0 || (p->kind != FcLinkPromptPair && p->kind != FcLinkPromptOta)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!can_show || s->shown) return ESP_ERR_INVALID_STATE;
    s->cur = *p;
    printable(s->cur.host, sizeof(s->cur.host));
    printable(s->cur.code, sizeof(s->cur.code));
    printable(s->cur.version, sizeof(s->cur.version));
    s->shown = true;
    s->since_ms = now_ms;
    return ESP_OK;
}

FcLinkAnswer fc_prompt_answer(const FcPromptState* s, uint32_t id) {
    if (id == 0) return FcLinkAnswerGone;
    if (s->shown && s->cur.id == id) return FcLinkAnswerPending;
    for (int i = 0; i < FC_PROMPT_HISTORY; i++) {
        if (s->done[i].id == id) return (FcLinkAnswer)s->done[i].answer;
    }
    return FcLinkAnswerGone;
}

static void record(FcPromptState* s, uint32_t id, FcLinkAnswer a) {
    s->done[s->done_next].id = id;
    s->done[s->done_next].answer = (uint8_t)a;
    s->done_next = (s->done_next + 1) % FC_PROMPT_HISTORY;
}

bool fc_prompt_close(FcPromptState* s, uint32_t id, FcLinkAnswer answer) {
    if (!s->shown || id == 0 || s->cur.id != id) return false;
    if (answer == FcLinkAnswerPending || answer > FcLinkAnswerGone) answer = FcLinkAnswerGone;
    if (answer == FcLinkAnswerAccept && s->cur.kind == FcLinkPromptPair) answer = FcLinkAnswerCancel;
    record(s, id, answer);
    s->shown = false;
    return true;
}

bool fc_prompt_close_any(FcPromptState* s) {
    return s->shown && fc_prompt_close(s, s->cur.id, FcLinkAnswerGone);
}

bool fc_prompt_expire(FcPromptState* s, uint32_t now_ms, uint32_t max_ms) {
    if (!s->shown || !fc_ms_elapsed(now_ms, s->since_ms, max_ms)) return false;
    return fc_prompt_close(s, s->cur.id, FcLinkAnswerGone);
}

bool fc_prompt_current(const FcPromptState* s, FcLinkPrompt* out) {
    if (!s->shown) return false;
    if (out != NULL) *out = s->cur;
    return true;
}

/* ---- Remote input queue ---- */

void fc_inject_init(FcInjectQueue* q) { memset(q, 0, sizeof(*q)); }

static void push(FcInjectQueue* q, FcInputOut o) {
    q->q[(q->head + q->count) % FC_INJECT_QUEUE] = o;
    q->count++;
}

esp_err_t fc_inject_key(FcInjectQueue* q, int link_key, bool long_press) {
    if (link_key < FcLinkKeyLeft || link_key > FcLinkKeyRight) return ESP_ERR_INVALID_ARG;
    if (q->count >= FC_INJECT_QUEUE) return ESP_ERR_NO_MEM;
    const FcInputOut o = {
        .kind = (uint8_t)(long_press ? FcInputOutKeyLong : FcInputOutKeyShort),
        .key = (int8_t)(link_key - FcLinkKeyLeft + FC_INPUT_KEY_LEFT),
    };
    push(q, o);
    return ESP_OK;
}

esp_err_t fc_inject_tap(FcInjectQueue* q, int x, int y) {
    if (x < 0 || y < 0 || x >= FC_LINK_SCREEN_W || y >= FC_LINK_SCREEN_H) return ESP_ERR_INVALID_ARG;
    if (q->count + 2 > FC_INJECT_QUEUE) return ESP_ERR_NO_MEM;
    FcInputOut o = { .kind = FcInputOutTouchDown, .key = FC_INPUT_KEY_NONE, .x = (int16_t)x, .y = (int16_t)y };
    push(q, o);
    o.kind = FcInputOutTouchUp;
    push(q, o);
    return ESP_OK;
}

bool fc_inject_pop(FcInjectQueue* q, FcInputOut* out) {
    if (q->count == 0) return false;
    *out = q->q[q->head];
    q->head = (q->head + 1) % FC_INJECT_QUEUE;
    q->count--;
    return true;
}

int fc_inject_next_need(const FcInjectQueue* q) {
    if (q->count == 0) return 0;
    return q->q[q->head].kind == FcInputOutTouchDown ? 2 : 1;
}

int fc_inject_room(const FcInjectQueue* q) { return FC_INJECT_QUEUE - q->count; }

/* ---- OTA ---- */

FcOtaResult fc_ota_precheck(const FcOtaCheckIn* in) {
    if (in->locked) return FcOtaLocked;
    if (in->busy) return FcOtaBusy;
    if (!in->has_slot) return FcOtaNoPartition;
    if (in->size == 0 || in->size > FC_OTA_MAX_BYTES || in->size > in->slot_bytes) return FcOtaTooLarge;
    if (!in->on_power && (!in->battery_valid || in->battery_pct < FC_OTA_MIN_BATTERY_PCT)) return FcOtaLowBattery;
    return FcOtaOk;
}

int fc_ota_tenths(uint32_t written, uint32_t total) {
    if (total == 0) return 0;
    if (written >= total) return 10;
    return (int)(((uint64_t)written * 10u) / total);
}

bool fc_ota_project_ok(const char* name, size_t field_size) {
    if (name == NULL) return false;
    const size_t want = sizeof(FC_OTA_PROJECT_NAME);  // with the NUL
    if (field_size < want) return false;
    return memcmp(name, FC_OTA_PROJECT_NAME, want) == 0;
}

uint32_t fc_ota_guard_count(bool stored_valid, uint32_t stored, FcResetKind reset) {
    if (reset == FcResetPowerOn || !stored_valid) stored = 0;
    if (stored > 1000u) stored = 0;  // nonsense in a record that passed its check
    if (reset == FcResetCrash) stored++;
    return stored;
}

void fc_power_clock_reset(FcPowerClock* c, uint32_t now_ms) {
    c->idle_since_ms = now_ms;
    c->locked_since_ms = now_ms;
}

FcPowerAct fc_power_decide(const FcPowerIn* in, FcPowerClock* c) {
    if (in->ota_held) {
        fc_power_clock_reset(c, in->now_ms);
        return FcPowerActNone;
    }
    if (in->pc_mode) fc_power_clock_reset(c, in->now_ms);
    if (in->prompt_shown) c->idle_since_ms = in->now_ms;
    if (in->locked) {
        if (in->key_pressed) return FcPowerActUnlock;
        if (in->pc_mode) return FcPowerActNone;
        return (uint32_t)(in->now_ms - c->locked_since_ms) >= in->sleep_after_ms ? FcPowerActSleep : FcPowerActNone;
    }
    if (in->finger_down) return FcPowerActNone;
    if (in->key_pressed) return FcPowerActLockKey;
    if (in->lock_timeout_ms == 0u) return FcPowerActNone;
    return (uint32_t)(in->now_ms - c->idle_since_ms) >= in->lock_timeout_ms ? FcPowerActLockIdle : FcPowerActNone;
}

bool fc_ota_guard_rollback(uint32_t count, bool on_ota_slot) { return on_ota_slot && count >= FC_OTA_GUARD_LIMIT; }
