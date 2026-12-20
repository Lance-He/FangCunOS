#include "fc_link_auth.h"

#include <string.h>

#include "fc_link_sha256.h"

void fc_link_hex(const uint8_t* in, size_t n, char* out) {
    static const char k_digits[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = k_digits[in[i] >> 4];
        out[2 * i + 1] = k_digits[in[i] & 0x0Fu];
    }
    out[2 * n] = '\0';
}

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool fc_link_unhex(const char* hex, uint8_t* out, size_t n) {
    if (hex == NULL || out == NULL) return false;
    for (size_t i = 0; i < n; i++) {
        const int hi = hexval(hex[2 * i]);
        const int lo = hi < 0 ? -1 : hexval(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return hex[2 * n] == '\0';
}

bool fc_link_ct_equal(const void* a, const void* b, size_t n) {
    const volatile uint8_t* x = (const volatile uint8_t*)a;
    const volatile uint8_t* y = (const volatile uint8_t*)b;
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++) diff |= (uint8_t)(x[i] ^ y[i]);
    return diff == 0;
}

void fc_link_token_hash(const uint8_t token[FC_LINK_TOKEN_BYTES], uint8_t out[FC_LINK_HASH_BYTES]) {
    fc_link_sha256(token, FC_LINK_TOKEN_BYTES, out);
}

/* ---- hosts ---- */

void fc_link_hosts_clear(FcLinkHosts* t) { memset(t, 0, sizeof(*t)); }

int fc_link_hosts_count(const FcLinkHosts* t) {
    int n = 0;
    for (int i = 0; i < FC_LINK_AUTH_HOSTS; i++) n += t->h[i].used ? 1 : 0;
    return n;
}

int fc_link_hosts_find(const FcLinkHosts* t, const uint8_t hash[FC_LINK_HASH_BYTES]) {
    int found = -1;
    for (int i = 0; i < FC_LINK_AUTH_HOSTS; i++) {
        const bool eq = fc_link_ct_equal(t->h[i].hash, hash, FC_LINK_HASH_BYTES);
        // No early exit: every slot is compared.
        if (eq && t->h[i].used && found < 0) found = i;
    }
    return found;
}

static void copy_name(char* dst, const char* src) {
    size_t n = 0;
    if (src != NULL) {
        while (src[n] != '\0' && n < FC_LINK_HOST_NAME_MAX) n++;
        memcpy(dst, src, n);
    }
    dst[n] = '\0';
}

int fc_link_hosts_add(FcLinkHosts* t, const char* name, const uint8_t hash[FC_LINK_HASH_BYTES]) {
    int slot = -1;
    for (int i = 0; i < FC_LINK_AUTH_HOSTS && slot < 0; i++) {
        if (!t->h[i].used) slot = i;
    }
    if (slot < 0) {
        slot = 0;
        for (int i = 1; i < FC_LINK_AUTH_HOSTS; i++) {
            if (t->h[i].seq < t->h[slot].seq) slot = i;
        }
    }
    FcLinkHost* h = &t->h[slot];
    memset(h, 0, sizeof(*h));
    h->used = true;
    copy_name(h->name, name);
    memcpy(h->hash, hash, FC_LINK_HASH_BYTES);
    h->seq = ++t->seq;
    return slot;
}

void fc_link_hosts_touch(FcLinkHosts* t, int i) {
    if (i < 0 || i >= FC_LINK_AUTH_HOSTS || !t->h[i].used) return;
    t->h[i].seq = ++t->seq;
}

void fc_link_hosts_remove(FcLinkHosts* t, int i) {
    if (i < 0 || i >= FC_LINK_AUTH_HOSTS) return;
    memset(&t->h[i], 0, sizeof(t->h[i]));
}

static void put32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

#define SLOT_BYTES (1 + FC_LINK_HOST_NAME_MAX + 1 + FC_LINK_HASH_BYTES + 4)

void fc_link_hosts_pack(const FcLinkHosts* t, uint8_t out[FC_LINK_HOSTS_BLOB_BYTES]) {
    memset(out, 0, FC_LINK_HOSTS_BLOB_BYTES);
    memcpy(out, "PLH1", 4);
    put32(out + 4, t->seq);
    for (int i = 0; i < FC_LINK_AUTH_HOSTS; i++) {
        uint8_t* p = out + 8 + i * SLOT_BYTES;
        const FcLinkHost* h = &t->h[i];
        if (!h->used) continue;
        p[0] = 1;
        memcpy(p + 1, h->name, strnlen(h->name, FC_LINK_HOST_NAME_MAX));
        memcpy(p + 1 + FC_LINK_HOST_NAME_MAX + 1, h->hash, FC_LINK_HASH_BYTES);
        put32(p + 1 + FC_LINK_HOST_NAME_MAX + 1 + FC_LINK_HASH_BYTES, h->seq);
    }
}

bool fc_link_hosts_unpack(FcLinkHosts* t, const uint8_t* blob, size_t len) {
    fc_link_hosts_clear(t);
    if (blob == NULL || len != FC_LINK_HOSTS_BLOB_BYTES || memcmp(blob, "PLH1", 4) != 0) return false;
    FcLinkHosts tmp;
    fc_link_hosts_clear(&tmp);
    tmp.seq = get32(blob + 4);
    for (int i = 0; i < FC_LINK_AUTH_HOSTS; i++) {
        const uint8_t* p = blob + 8 + i * SLOT_BYTES;
        if (p[0] == 0) continue;
        if (p[0] != 1 || p[1 + FC_LINK_HOST_NAME_MAX] != 0) return false;
        FcLinkHost* h = &tmp.h[i];
        h->used = true;
        memcpy(h->name, p + 1, FC_LINK_HOST_NAME_MAX + 1);
        memcpy(h->hash, p + 1 + FC_LINK_HOST_NAME_MAX + 1, FC_LINK_HASH_BYTES);
        h->seq = get32(p + 1 + FC_LINK_HOST_NAME_MAX + 1 + FC_LINK_HASH_BYTES);
        if (h->seq > tmp.seq) tmp.seq = h->seq;
    }
    *t = tmp;
    return true;
}

/* ---- rate ---- */

bool fc_link_rate_allow(FcLinkRate* r, uint32_t now, uint32_t max, uint32_t window_ms) {
    if (max > FC_LINK_RATE_SLOTS) max = FC_LINK_RATE_SLOTS;
    uint8_t k = 0;
    for (uint8_t i = 0; i < r->n; i++) {
        if ((uint32_t)(now - r->t[i]) < window_ms) r->t[k++] = r->t[i];
    }
    r->n = k;
    if (r->n >= max) return false;
    r->t[r->n++] = now;
    return true;
}

/* ---- pairing ---- */

bool fc_link_pair_open(const FcLinkPair* p, uint32_t now) {
    return p->active && (uint32_t)(now - p->started_ms) < FC_LINK_PAIR_TTL_MS;
}

bool fc_link_pair_timed_out(const FcLinkPair* p, uint32_t now) {
    return p->active && (uint32_t)(now - p->started_ms) >= FC_LINK_PAIR_TTL_MS;
}

void fc_link_pair_begin(FcLinkPair* p, uint32_t now, const char* host,
                         const uint8_t rnd[FC_LINK_PAIR_RANDOM_BYTES]) {
    memset(p, 0, sizeof(*p));
    p->active = true;
    p->started_ms = now;
    copy_name(p->host, host);
    fc_link_hex(rnd, 8, p->pair_id);
    uint64_t v = 0;
    for (int i = 8; i < 16; i++) v = (v << 8) | rnd[i];
    uint32_t c = (uint32_t)(v % 1000000u);
    for (int i = 5; i >= 0; i--) {
        p->code[i] = (char)('0' + c % 10u);
        c /= 10u;
    }
    p->code[6] = '\0';
}

FcLinkPairResult fc_link_pair_confirm(FcLinkPair* p, uint32_t now, const char* pair_id, const char* code) {
    if (pair_id == NULL || code == NULL || strlen(pair_id) != 16 || strlen(code) != 6) {
        return FcLinkPairExpired;
    }
    if (!p->active || !fc_link_ct_equal(p->pair_id, pair_id, 16)) return FcLinkPairExpired;
    if (!fc_link_pair_open(p, now)) {
        fc_link_pair_end(p);
        return FcLinkPairExpired;
    }
    if (fc_link_ct_equal(p->code, code, 6)) {
        fc_link_pair_end(p);
        return FcLinkPairOk;
    }
    if (++p->wrong >= FC_LINK_PAIR_TRIES) fc_link_pair_end(p);
    return FcLinkPairWrong;
}

void fc_link_pair_end(FcLinkPair* p) {
    const uint32_t prompt = p->prompt_id;
    memset(p, 0, sizeof(*p));
    p->prompt_id = prompt;  // the caller may still need it to close the prompt
}
