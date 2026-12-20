/*
 * fc_link_auth: tokens, paired computers, the pairing state machine and rate
 * limits (design §4.1 / §6, protocol §3.2). Pure C; the caller supplies the
 * time (ms, wrapping u32) and random bytes (esp_fill_random on the device).
 *
 * - A token is 16 random bytes, sent as 32 lower-case hex digits; only its
 *   SHA-256 is kept (RAM and NVS). Lookups compare against every slot without an
 *   early exit (constant time).
 * - At most FC_LINK_AUTH_HOSTS computers; adding one more evicts the least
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

#define FC_LINK_AUTH_HOSTS 4
#define FC_LINK_HOST_NAME_MAX 32
#define FC_LINK_TOKEN_BYTES 16
#define FC_LINK_TOKEN_HEX 32
#define FC_LINK_HASH_BYTES 32

/* ---- tokens ---- */

/// Lower-case hex of `n` bytes into `out` (2n + 1 bytes).
void fc_link_hex(const uint8_t* in, size_t n, char* out);
/// Parse exactly 2n hex digits (either case). False on anything else.
bool fc_link_unhex(const char* hex, uint8_t* out, size_t n);
/// Compare without an early exit.
bool fc_link_ct_equal(const void* a, const void* b, size_t n);
/// SHA-256 of the 16 token bytes.
void fc_link_token_hash(const uint8_t token[FC_LINK_TOKEN_BYTES], uint8_t out[FC_LINK_HASH_BYTES]);

/* ---- paired computers ---- */

typedef struct {
    bool used;
    char name[FC_LINK_HOST_NAME_MAX + 1];
    uint8_t hash[FC_LINK_HASH_BYTES];
    uint32_t seq;  ///< last use; larger = more recent
} FcLinkHost;

typedef struct {
    FcLinkHost h[FC_LINK_AUTH_HOSTS];
    uint32_t seq;  ///< last handed out
} FcLinkHosts;

void fc_link_hosts_clear(FcLinkHosts* t);
int fc_link_hosts_count(const FcLinkHosts* t);
/// Index of the host with this token hash, or -1. Constant time over all slots.
int fc_link_hosts_find(const FcLinkHosts* t, const uint8_t hash[FC_LINK_HASH_BYTES]);
/// Store a new host (free slot first, else evict the least recently used).
/// Returns the slot.
int fc_link_hosts_add(FcLinkHosts* t, const char* name, const uint8_t hash[FC_LINK_HASH_BYTES]);
/// Mark slot `i` as just used.
void fc_link_hosts_touch(FcLinkHosts* t, int i);
void fc_link_hosts_remove(FcLinkHosts* t, int i);

/// Fixed-size NVS blob: "PLH1", u32 seq, then per slot u8 used, name[33], hash[32], u32 seq.
#define FC_LINK_HOSTS_BLOB_BYTES (8 + FC_LINK_AUTH_HOSTS * (1 + FC_LINK_HOST_NAME_MAX + 1 + FC_LINK_HASH_BYTES + 4))
void fc_link_hosts_pack(const FcLinkHosts* t, uint8_t out[FC_LINK_HOSTS_BLOB_BYTES]);
/// False (and `t` cleared) when the blob is not a valid one.
bool fc_link_hosts_unpack(FcLinkHosts* t, const uint8_t* blob, size_t len);

/* ---- rate limit: at most `max` events per sliding `window_ms` ---- */

#define FC_LINK_RATE_SLOTS 8

typedef struct {
    uint32_t t[FC_LINK_RATE_SLOTS];
    uint8_t n;
} FcLinkRate;

/// Record an event at `now` if allowed. `max` <= FC_LINK_RATE_SLOTS.
bool fc_link_rate_allow(FcLinkRate* r, uint32_t now_ms, uint32_t max, uint32_t window_ms);

/* ---- pairing ---- */

#define FC_LINK_PAIR_TTL_MS 120000u
#define FC_LINK_PAIR_TRIES 3
#define FC_LINK_PAIR_RATE_MAX 5
#define FC_LINK_PAIR_RATE_WINDOW_MS 60000u
#define FC_LINK_PAIR_RANDOM_BYTES 16

typedef struct {
    bool active;
    char pair_id[17];
    char code[7];
    char host[FC_LINK_HOST_NAME_MAX + 1];
    uint32_t started_ms;
    uint8_t wrong;
    uint32_t prompt_id;  ///< set by the caller after fc_link_prompt_show
} FcLinkPair;

typedef enum {
    FcLinkPairOk = 0,     ///< code right: the session has ended, issue a token
    FcLinkPairWrong,      ///< 403 declined (the 3rd wrong code also ends the session)
    FcLinkPairExpired,    ///< 410: unknown / voided / timed-out pair_id
} FcLinkPairResult;

/// True while a pairing is open and not timed out.
bool fc_link_pair_open(const FcLinkPair* p, uint32_t now_ms);
/// Start a pairing: pair_id from random bytes 0..7, code from 8..15.
void fc_link_pair_begin(FcLinkPair* p, uint32_t now_ms, const char* host,
                         const uint8_t rnd[FC_LINK_PAIR_RANDOM_BYTES]);
FcLinkPairResult fc_link_pair_confirm(FcLinkPair* p, uint32_t now_ms, const char* pair_id, const char* code);
/// True if open but past its 120 s (the caller then closes the prompt and ends it).
bool fc_link_pair_timed_out(const FcLinkPair* p, uint32_t now_ms);
void fc_link_pair_end(FcLinkPair* p);

#ifdef __cplusplus
}
#endif
