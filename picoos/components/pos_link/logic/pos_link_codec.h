/*
 * pos_link_codec: the PLF1 frame (protocol §3.4): 16-byte header + RLE4 records
 * [u8 gray][LEB128 run]. Input is the packed 4-bit image of pos_screen_copy():
 * two pixels per byte, even pixel in the low nibble, rows of w / 2 bytes.
 * Adjacent pixels of the same gray always merge into one record (also across rows).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POS_LINK_FRAME_HEADER_BYTES 16
#define POS_LINK_FRAME_ENC_RLE4 1
#define POS_LINK_FRAME_FLAG_LOCKED 0x01
#define POS_LINK_FRAME_FLAG_APP 0x02

/// Bytes of the RLE4 data for a packed w x h image (w even). 0 for bad arguments.
size_t pos_link_rle4_size(const uint8_t* packed, uint32_t w, uint32_t h);
/// Encode into `out`; returns the bytes written, 0 if `cap` is too small or the
/// arguments are bad.
size_t pos_link_rle4_encode(const uint8_t* packed, uint32_t w, uint32_t h, uint8_t* out, size_t cap);
/// Decode (reference, used by the tests): fills `w * h` gray values (one per
/// byte) into `pixels`. False on every error the protocol lists.
bool pos_link_rle4_decode(const uint8_t* data, size_t len, uint32_t w, uint32_t h, uint8_t* pixels);
/// Write the 16-byte PLF1 header.
void pos_link_frame_header(uint8_t out[POS_LINK_FRAME_HEADER_BYTES], uint16_t w, uint16_t h, uint32_t frame_id,
                           uint8_t flags);

#ifdef __cplusplus
}
#endif
