/*
 * pos_link_sha256: a small SHA-256 (FIPS 180-4) for token hashes.
 * Pure C, host-tested; no mbedtls / PSA needed for 16-byte inputs.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t h[8];
    uint64_t bytes;
    uint8_t block[64];
    uint32_t used;
} PosLinkSha256;

void pos_link_sha256_init(PosLinkSha256* ctx);
void pos_link_sha256_update(PosLinkSha256* ctx, const void* data, size_t len);
void pos_link_sha256_final(PosLinkSha256* ctx, uint8_t out[32]);
/// One-shot.
void pos_link_sha256(const void* data, size_t len, uint8_t out[32]);

#ifdef __cplusplus
}
#endif
