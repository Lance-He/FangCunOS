/*
 * pos_link_auth: tokens, paired computers, the pairing state machine and rate
 * limits (design §4.1 / §6, protocol §3.2). Pure C; the caller supplies the
 * time (ms, wrapping u32) and random bytes (esp_fill_random on the device).
 *
 * - A token is 16 random bytes, sent as 32 lower-case hex digits; only its
 *   SHA-256 is kept (RAM and NVS). Lookups compare against every slot without an
 *   early exit (constant time).
 * - At most POS_LINK_AUTH_HOSTS computers; adding one more evicts the least
 *   recently used.
 * - One pairing at a time: a 6-digit code, 120 s, void after 3 wrong codes.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POS_LINK_AUTH_HOSTS 4
#define POS_LINK_HOST_NAME_MAX 32
#define POS_LINK_TOKEN_BYTES 16
#define POS_LINK_TOKEN_HEX 32
#define POS_LINK_HASH_BYTES 32

/* ---- tokens ---- */

/// Lower-case hex of `n` bytes into `out` (2n + 1 bytes).
void pos_link_hex(const uint8_t* in, size_t n, char* out);
/// Parse exactly 2n hex digits (either case). False on anything else.
bool pos_link_unhex(const char* hex, uint8_t* out, size_t n);
/// Compare without an early exit.
bool pos_link_ct_equal(const void* a, const void* b, size_t n);
/// SHA-256 of the 16 token bytes.
void pos_link_token_hash(const uint8_t token[POS_LINK_TOKEN_BYTES], uint8_t out[POS_LINK_HASH_BYTES]);

/* ---- paired computers ---- */

typedef struct {
    bool used;
    char name[POS_LINK_HOST_NAME_MAX + 1];
    uint8_t hash[POS_LINK_HASH_BYTES];
    uint32_t seq;  ///< last use; larger = more recent
} PosLinkHost;

typedef struct {
    PosLinkHost h[POS_LINK_AUTH_HOSTS];
    uint32_t seq;  ///< last handed out
} PosLinkHosts;

void pos_link_hosts_clear(PosLinkHosts* t);
int pos_link_hosts_count(const PosLinkHosts* t);
/// Index of the host with this token hash, or -1. Constant time over all slots.
int pos_link_hosts_find(const PosLinkHosts* t, const uint8_t hash[POS_LINK_HASH_BYTES]);
/// Store a new host (free slot first, else evict the least recently used).
/// Returns the slot.
int pos_link_hosts_add(PosLinkHosts* t, const char* name, const uint8_t hash[POS_LINK_HASH_BYTES]);
/// Mark slot `i` as just used.
void pos_link_hosts_touch(PosLinkHosts* t, int i);
void pos_link_hosts_remove(PosLinkHosts* t, int i);

/// Fixed-size NVS blob: "PLH1", u32 seq, then per slot u8 used, name[33], hash[32], u32 seq.
#define POS_LINK_HOSTS_BLOB_BYTES (8 + POS_LINK_AUTH_HOSTS * (1 + POS_LINK_HOST_NAME_MAX + 1 + POS_LINK_HASH_BYTES + 4))
void pos_link_hosts_pack(const PosLinkHosts* t, uint8_t out[POS_LINK_HOSTS_BLOB_BYTES]);
/// False (and `t` cleared) when the blob is not a valid one.
bool pos_link_hosts_unpack(PosLinkHosts* t, const uint8_t* blob, size_t len);

/* ---- rate limit: at most `max` events per sliding `window_ms` ---- */

#define POS_LINK_RATE_SLOTS 8

typedef struct {
    uint32_t t[POS_LINK_RATE_SLOTS];
    uint8_t n;
} PosLinkRate;

/// Record an event at `now` if allowed. `max` <= POS_LINK_RATE_SLOTS.
bool pos_link_rate_allow(PosLinkRate* r, uint32_t now_ms, uint32_t max, uint32_t window_ms);

/* ---- pairing ---- */

#define POS_LINK_PAIR_TTL_MS 120000u
#define POS_LINK_PAIR_TRIES 3
#define POS_LINK_PAIR_RATE_MAX 5
#define POS_LINK_PAIR_RATE_WINDOW_MS 60000u
#define POS_LINK_PAIR_RANDOM_BYTES 16

typedef struct {
    bool active;
    char pair_id[17];
    char code[7];
    char host[POS_LINK_HOST_NAME_MAX + 1];
    uint32_t started_ms;
    uint8_t wrong;
    uint32_t prompt_id;  ///< set by the caller after pos_link_prompt_show
} PosLinkPair;

typedef enum {
    PosLinkPairOk = 0,     ///< code right: the session has ended, issue a token
    PosLinkPairWrong,      ///< 403 declined (the 3rd wrong code also ends the session)
    PosLinkPairExpired,    ///< 410: unknown / voided / timed-out pair_id
} PosLinkPairResult;

/// True while a pairing is open and not timed out.
bool pos_link_pair_open(const PosLinkPair* p, uint32_t now_ms);
/// Start a pairing: pair_id from random bytes 0..7, code from 8..15.
void pos_link_pair_begin(PosLinkPair* p, uint32_t now_ms, const char* host,
                         const uint8_t rnd[POS_LINK_PAIR_RANDOM_BYTES]);
PosLinkPairResult pos_link_pair_confirm(PosLinkPair* p, uint32_t now_ms, const char* pair_id, const char* code);
/// True if open but past its 120 s (the caller then closes the prompt and ends it).
bool pos_link_pair_timed_out(const PosLinkPair* p, uint32_t now_ms);
void pos_link_pair_end(PosLinkPair* p);

#ifdef __cplusplus
}
#endif
