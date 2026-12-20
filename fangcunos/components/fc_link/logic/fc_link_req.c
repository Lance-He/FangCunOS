#include "fc_link_req.h"

#include <math.h>
#include <string.h>

#include "cJSON.h"
#include "fc_link_auth.h"
#include "fc_link_names.h"

/* Length of the UTF-8 sequence starting at `s` (1 for a stray byte). */
static size_t seq_len(const unsigned char* s) {
    const unsigned char c = s[0];
    size_t n = 1;
    if (c >= 0xC0 && c < 0xE0) n = 2;
    else if (c >= 0xE0 && c < 0xF0) n = 3;
    else if (c >= 0xF0 && c < 0xF8) n = 4;
    for (size_t i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) return 1;
    }
    return n;
}

size_t fc_link_printable(char* dst, size_t dst_size, const char* src, size_t max_chars) {
    if (dst == NULL || dst_size == 0) return 0;
    size_t o = 0;
    const unsigned char* s = (const unsigned char*)(src != NULL ? src : "");
    for (size_t chars = 0; *s != '\0' && chars < max_chars && o + 1 < dst_size; chars++) {
        const size_t n = seq_len(s);
        dst[o++] = (n == 1 && *s >= 0x20 && *s < 0x7F) ? (char)*s : '?';
        s += n;
    }
    dst[o] = '\0';
    return o;
}

static size_t utf8_chars(const char* s) {
    size_t n = 0;
    const unsigned char* p = (const unsigned char*)s;
    while (*p != '\0') {
        p += seq_len(p);
        n++;
    }
    return n;
}

static cJSON* parse(const char* body, size_t len) {
    if (body == NULL || len == 0 || len > FC_LINK_BODY_MAX) return NULL;
    cJSON* root = cJSON_ParseWithLength(body, len);
    if (root != NULL && !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return NULL;
    }
    return root;
}

static const char* get_str(const cJSON* root, const char* key) {
    const cJSON* it = cJSON_GetObjectItemCaseSensitive(root, key);
    return cJSON_IsString(it) ? it->valuestring : NULL;
}

/* Integer value of `key` in [lo, hi]. */
static bool get_int(const cJSON* root, const char* key, double lo, double hi, double* out) {
    const cJSON* it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (!cJSON_IsNumber(it)) return false;
    const double v = it->valuedouble;
    if (!(v >= lo && v <= hi) || floor(v) != v) return false;
    *out = v;
    return true;
}

bool fc_link_parse_pair_request(const char* body, size_t len, char host[33]) {
    cJSON* root = parse(body, len);
    if (root == NULL) return false;
    const char* h = get_str(root, "host");
    bool ok = false;
    if (h != NULL) {
        const size_t chars = utf8_chars(h);
        if (chars >= 1 && chars <= 32) {
            fc_link_printable(host, 33, h, 32);
            ok = true;
        }
    }
    cJSON_Delete(root);
    return ok;
}

bool fc_link_parse_pair_confirm(const char* body, size_t len, char pair_id[17], char code[7]) {
    cJSON* root = parse(body, len);
    if (root == NULL) return false;
    const char* id = get_str(root, "pair_id");
    const char* c = get_str(root, "code");
    bool ok = id != NULL && c != NULL && fc_link_lowerhex_valid(id, 16) && strlen(c) == 6;
    for (int i = 0; ok && i < 6; i++) ok = c[i] >= '0' && c[i] <= '9';
    if (ok) {
        memcpy(pair_id, id, 17);
        memcpy(code, c, 7);
    }
    cJSON_Delete(root);
    return ok;
}

bool fc_link_parse_input(const char* body, size_t len, int w, int h, FcLinkInput* out) {
    cJSON* root = parse(body, len);
    if (root == NULL || out == NULL) {
        cJSON_Delete(root);
        return false;
    }
    memset(out, 0, sizeof(*out));
    const char* kind = get_str(root, "kind");
    bool ok = false;
    if (kind != NULL && strcmp(kind, "key") == 0) {
        const char* key = get_str(root, "key");
        const cJSON* lp = cJSON_GetObjectItemCaseSensitive(root, "long");
        out->kind = FcLinkInputKey;
        if (key != NULL) {
            if (strcmp(key, "left") == 0) out->key = 1;
            if (strcmp(key, "middle") == 0) out->key = 2;
            if (strcmp(key, "right") == 0) out->key = 3;
        }
        ok = out->key != 0 && (lp == NULL || cJSON_IsBool(lp));
        out->long_press = lp != NULL && cJSON_IsTrue(lp);
    } else if (kind != NULL && strcmp(kind, "tap") == 0) {
        double x = 0, y = 0;
        out->kind = FcLinkInputTap;
        ok = w > 0 && h > 0 && get_int(root, "x", 0, (double)w - 1, &x) && get_int(root, "y", 0, (double)h - 1, &y);
        out->x = (int)x;
        out->y = (int)y;
    }
    cJSON_Delete(root);
    return ok;
}

bool fc_link_parse_ota_begin(const char* body, size_t len, FcLinkOtaReq* out) {
    cJSON* root = parse(body, len);
    if (root == NULL || out == NULL) {
        cJSON_Delete(root);
        return false;
    }
    memset(out, 0, sizeof(*out));
    double size = 0;
    const char* sha = get_str(root, "sha256");
    const char* ver = get_str(root, "version");
    bool ok = get_int(root, "size", 1, 1e15, &size) && sha != NULL && strlen(sha) == 64 &&
              fc_link_unhex(sha, out->sha256, 32) && ver != NULL;
    if (ok) {
        const size_t chars = utf8_chars(ver);
        ok = chars >= 1 && chars <= sizeof(out->version) - 1;
    }
    if (ok) {
        out->size = size > 4294967295.0 ? UINT32_MAX : (uint32_t)size;
        fc_link_printable(out->version, sizeof(out->version), ver, sizeof(out->version) - 1);
    }
    cJSON_Delete(root);
    return ok;
}

/* ---- OTA session ---- */

bool fc_link_ota_idle(const FcLinkOta* o, uint32_t now) {
    return (o->state == FcLinkOtaOpen || o->state == FcLinkOtaDone) &&
           (uint32_t)(now - o->last_ms) >= FC_LINK_OTA_IDLE_MS;
}

bool fc_link_ota_match(const FcLinkOta* o, const char* id, unsigned mask) {
    if (id == NULL || o->state == FcLinkOtaIdle || (mask & (1u << o->state)) == 0) return false;
    return strlen(id) == 16 && fc_link_ct_equal(o->id, id, 16);
}

/* ---- staging ---- */

static int find_dir(const FcLinkStages* t, const char* dir) {
    for (int i = 0; i < FC_LINK_STAGE_SLOTS; i++) {
        if (t->s[i].used && strcmp(t->s[i].dir, dir) == 0) return i;
    }
    return -1;
}

int fc_link_stage_put_begin(FcLinkStages* t, const char* dir, int owner, uint32_t now) {
    if (dir == NULL || strlen(dir) > 64) return -1;
    int i = find_dir(t, dir);
    if (i >= 0) {
        if (t->s[i].committing || t->s[i].owner != owner) return -1;
    } else {
        for (int k = 0; k < FC_LINK_STAGE_SLOTS && i < 0; k++) {
            if (!t->s[k].used) i = k;
        }
        if (i < 0) return -1;
        memset(&t->s[i], 0, sizeof(t->s[i]));
        t->s[i].used = true;
        strcpy(t->s[i].dir, dir);
        t->s[i].owner = owner;
    }
    t->s[i].writers++;
    t->s[i].staged = true;
    t->s[i].last_ms = now;
    return i;
}

void fc_link_stage_put_end(FcLinkStages* t, int slot, uint32_t now) {
    if (slot < 0 || slot >= FC_LINK_STAGE_SLOTS || !t->s[slot].used) return;
    if (t->s[slot].writers > 0) t->s[slot].writers--;
    t->s[slot].last_ms = now;
}

int fc_link_stage_claim(FcLinkStages* t, const char* dir, int owner) {
    if (dir == NULL || strlen(dir) > 64) return -1;
    int i = find_dir(t, dir);
    if (i >= 0) {
        if (t->s[i].writers > 0 || t->s[i].committing || t->s[i].owner != owner) return -1;
    } else {
        for (int k = 0; k < FC_LINK_STAGE_SLOTS && i < 0; k++) {
            if (!t->s[k].used) i = k;
        }
        if (i < 0) return -1;
        memset(&t->s[i], 0, sizeof(t->s[i]));
        t->s[i].used = true;
        strcpy(t->s[i].dir, dir);
        t->s[i].owner = owner;
    }
    t->s[i].committing = true;
    return i;
}

void fc_link_stage_unclaim(FcLinkStages* t, int slot, uint32_t now) {
    if (slot < 0 || slot >= FC_LINK_STAGE_SLOTS || !t->s[slot].used) return;
    t->s[slot].committing = false;
    t->s[slot].last_ms = now;
}

void fc_link_stage_drop(FcLinkStages* t, int slot) {
    if (slot < 0 || slot >= FC_LINK_STAGE_SLOTS) return;
    memset(&t->s[slot], 0, sizeof(t->s[slot]));
}

void fc_link_stage_release(FcLinkStages* t, int slot, uint32_t now) {
    if (slot < 0 || slot >= FC_LINK_STAGE_SLOTS || !t->s[slot].used) return;
    if (t->s[slot].staged) {
        fc_link_stage_unclaim(t, slot, now);
    } else {
        fc_link_stage_drop(t, slot);
    }
}

bool fc_link_stage_take_expired(FcLinkStages* t, uint32_t now, char dir[65]) {
    for (int i = 0; i < FC_LINK_STAGE_SLOTS; i++) {
        FcLinkStageSlot* s = &t->s[i];
        if (s->used && s->writers == 0 && !s->committing && (uint32_t)(now - s->last_ms) >= FC_LINK_STAGE_IDLE_MS) {
            memcpy(dir, s->dir, sizeof(s->dir));
            fc_link_stage_drop(t, i);
            return true;
        }
    }
    return false;
}
