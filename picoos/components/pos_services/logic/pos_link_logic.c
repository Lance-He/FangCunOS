/*
 * Pure parts of the PicoLink system side (pos_link_logic.h).
 */
#include "pos_link_logic.h"

#include <string.h>

#include "pos_svc_util.h"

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

void pos_logline_parse(char* buf, PosLogLine* out) {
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
    pos_utf8_copy(out->text, sizeof(out->text), text);
}

/* ---- Log ring ---- */

void pos_logring_reset(PosLogRing* r, PosLogLine* storage, uint32_t cap) {
    r->lines = storage;
    r->cap = storage != NULL ? cap : 0;
    r->next_seq = 1;
}

uint32_t pos_logring_push(PosLogRing* r, const PosLogLine* line) {
    if (r->cap == 0 || line == NULL) return 0;
    const uint32_t seq = r->next_seq++;
    if (r->next_seq == 0) r->next_seq = 1;  // after 4 billion lines; never in practice
    PosLogLine* slot = &r->lines[(seq - 1u) % r->cap];
    *slot = *line;
    slot->seq = seq;
    return seq;
}

uint32_t pos_logring_newest(const PosLogRing* r) { return r->next_seq - 1u; }

int pos_logring_copy(const PosLogRing* r, uint32_t after, PosLogLine* out, int max, uint32_t* dropped) {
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

void pos_prompt_init(PosPromptState* s) { memset(s, 0, sizeof(*s)); }

// Terminate and replace bytes below 0x20 (and DEL); UTF-8 above 0x7F stays.
static void printable(char* s, size_t size) {
    s[size - 1] = '\0';
    for (size_t i = 0; s[i] != '\0'; i++) {
        if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7F) s[i] = ' ';
    }
}

esp_err_t pos_prompt_show(PosPromptState* s, const PosLinkPrompt* p, bool can_show, uint32_t now_ms) {
    if (p == NULL || p->id == 0 || (p->kind != PosLinkPromptPair && p->kind != PosLinkPromptOta)) {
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

PosLinkAnswer pos_prompt_answer(const PosPromptState* s, uint32_t id) {
    if (id == 0) return PosLinkAnswerGone;
    if (s->shown && s->cur.id == id) return PosLinkAnswerPending;
    for (int i = 0; i < POS_PROMPT_HISTORY; i++) {
        if (s->done[i].id == id) return (PosLinkAnswer)s->done[i].answer;
    }
    return PosLinkAnswerGone;
}

static void record(PosPromptState* s, uint32_t id, PosLinkAnswer a) {
    s->done[s->done_next].id = id;
    s->done[s->done_next].answer = (uint8_t)a;
    s->done_next = (s->done_next + 1) % POS_PROMPT_HISTORY;
}

bool pos_prompt_close(PosPromptState* s, uint32_t id, PosLinkAnswer answer) {
    if (!s->shown || id == 0 || s->cur.id != id) return false;
    if (answer == PosLinkAnswerPending || answer > PosLinkAnswerGone) answer = PosLinkAnswerGone;
    if (answer == PosLinkAnswerAccept && s->cur.kind == PosLinkPromptPair) answer = PosLinkAnswerCancel;
    record(s, id, answer);
    s->shown = false;
    return true;
}

bool pos_prompt_close_any(PosPromptState* s) {
    return s->shown && pos_prompt_close(s, s->cur.id, PosLinkAnswerGone);
}

bool pos_prompt_expire(PosPromptState* s, uint32_t now_ms, uint32_t max_ms) {
    if (!s->shown || !pos_ms_elapsed(now_ms, s->since_ms, max_ms)) return false;
    return pos_prompt_close(s, s->cur.id, PosLinkAnswerGone);
}

bool pos_prompt_current(const PosPromptState* s, PosLinkPrompt* out) {
    if (!s->shown) return false;
    if (out != NULL) *out = s->cur;
    return true;
}

/* ---- Remote input queue ---- */

void pos_inject_init(PosInjectQueue* q) { memset(q, 0, sizeof(*q)); }

static void push(PosInjectQueue* q, PosInputOut o) {
    q->q[(q->head + q->count) % POS_INJECT_QUEUE] = o;
    q->count++;
}

esp_err_t pos_inject_key(PosInjectQueue* q, int link_key, bool long_press) {
    if (link_key < PosLinkKeyLeft || link_key > PosLinkKeyRight) return ESP_ERR_INVALID_ARG;
    if (q->count >= POS_INJECT_QUEUE) return ESP_ERR_NO_MEM;
    const PosInputOut o = {
        .kind = (uint8_t)(long_press ? PosInputOutKeyLong : PosInputOutKeyShort),
        .key = (int8_t)(link_key - PosLinkKeyLeft + POS_INPUT_KEY_LEFT),
    };
    push(q, o);
    return ESP_OK;
}

esp_err_t pos_inject_tap(PosInjectQueue* q, int x, int y) {
    if (x < 0 || y < 0 || x >= POS_LINK_SCREEN_W || y >= POS_LINK_SCREEN_H) return ESP_ERR_INVALID_ARG;
    if (q->count + 2 > POS_INJECT_QUEUE) return ESP_ERR_NO_MEM;
    PosInputOut o = { .kind = PosInputOutTouchDown, .key = POS_INPUT_KEY_NONE, .x = (int16_t)x, .y = (int16_t)y };
    push(q, o);
    o.kind = PosInputOutTouchUp;
    push(q, o);
    return ESP_OK;
}

bool pos_inject_pop(PosInjectQueue* q, PosInputOut* out) {
    if (q->count == 0) return false;
    *out = q->q[q->head];
    q->head = (q->head + 1) % POS_INJECT_QUEUE;
    q->count--;
    return true;
}

int pos_inject_next_need(const PosInjectQueue* q) {
    if (q->count == 0) return 0;
    return q->q[q->head].kind == PosInputOutTouchDown ? 2 : 1;
}

int pos_inject_room(const PosInjectQueue* q) { return POS_INJECT_QUEUE - q->count; }

/* ---- OTA ---- */

PosOtaResult pos_ota_precheck(const PosOtaCheckIn* in) {
    if (in->locked) return PosOtaLocked;
    if (in->busy) return PosOtaBusy;
    if (!in->has_slot) return PosOtaNoPartition;
    if (in->size == 0 || in->size > POS_OTA_MAX_BYTES || in->size > in->slot_bytes) return PosOtaTooLarge;
    if (!in->on_power && (!in->battery_valid || in->battery_pct < POS_OTA_MIN_BATTERY_PCT)) return PosOtaLowBattery;
    return PosOtaOk;
}

int pos_ota_tenths(uint32_t written, uint32_t total) {
    if (total == 0) return 0;
    if (written >= total) return 10;
    return (int)(((uint64_t)written * 10u) / total);
}

bool pos_ota_project_ok(const char* name, size_t field_size) {
    if (name == NULL) return false;
    const size_t want = sizeof(POS_OTA_PROJECT_NAME);  // with the NUL
    if (field_size < want) return false;
    return memcmp(name, POS_OTA_PROJECT_NAME, want) == 0;
}

uint32_t pos_ota_guard_count(bool stored_valid, uint32_t stored, PosResetKind reset) {
    if (reset == PosResetPowerOn || !stored_valid) stored = 0;
    if (stored > 1000u) stored = 0;  // nonsense in a record that passed its check
    if (reset == PosResetCrash) stored++;
    return stored;
}

void pos_power_clock_reset(PosPowerClock* c, uint32_t now_ms) {
    c->idle_since_ms = now_ms;
    c->locked_since_ms = now_ms;
}

PosPowerAct pos_power_decide(const PosPowerIn* in, PosPowerClock* c) {
    if (in->ota_held) {
        pos_power_clock_reset(c, in->now_ms);
        return PosPowerActNone;
    }
    if (in->pc_mode) pos_power_clock_reset(c, in->now_ms);
    if (in->prompt_shown) c->idle_since_ms = in->now_ms;
    if (in->locked) {
        if (in->key_pressed) return PosPowerActUnlock;
        if (in->pc_mode) return PosPowerActNone;
        return (uint32_t)(in->now_ms - c->locked_since_ms) >= in->sleep_after_ms ? PosPowerActSleep : PosPowerActNone;
    }
    if (in->finger_down) return PosPowerActNone;
    if (in->key_pressed) return PosPowerActLockKey;
    if (in->lock_timeout_ms == 0u) return PosPowerActNone;
    return (uint32_t)(in->now_ms - c->idle_since_ms) >= in->lock_timeout_ms ? PosPowerActLockIdle : PosPowerActNone;
}

bool pos_ota_guard_rollback(uint32_t count, bool on_ota_slot) { return on_ota_slot && count >= POS_OTA_GUARD_LIMIT; }
