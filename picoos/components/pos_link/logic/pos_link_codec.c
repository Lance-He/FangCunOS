#include "pos_link_codec.h"

#include <string.h>

static size_t leb_size(uint32_t v) {
    size_t n = 1;
    while (v >= 0x80u) {
        v >>= 7;
        n++;
    }
    return n;
}

static size_t leb_put(uint8_t* out, uint32_t v) {
    size_t n = 0;
    while (v >= 0x80u) {
        out[n++] = (uint8_t)(v | 0x80u);
        v >>= 7;
    }
    out[n++] = (uint8_t)v;
    return n;
}

typedef struct {
    uint8_t* out;  ///< NULL: only count
    size_t cap;
    size_t len;
    bool overflow;
} Sink;

static void emit(Sink* s, uint8_t gray, uint32_t run) {
    const size_t need = 1u + leb_size(run);
    if (s->out != NULL) {
        if (s->len + need > s->cap) {
            s->overflow = true;
            return;
        }
        s->out[s->len] = gray;
        leb_put(s->out + s->len + 1, run);
    }
    s->len += need;
}

static bool run_all(const uint8_t* packed, uint32_t w, uint32_t h, Sink* s) {
    if (packed == NULL || w == 0 || h == 0 || (w & 1u) != 0) return false;
    const size_t bytes = (size_t)w / 2u * h;
    uint8_t cur = (uint8_t)(packed[0] & 0x0Fu);
    uint32_t run = 0;
    for (size_t i = 0; i < bytes; i++) {
        const uint8_t b = packed[i];
        // Fast path: whole byte of the current gray.
        const uint8_t lo = (uint8_t)(b & 0x0Fu);
        const uint8_t hi = (uint8_t)(b >> 4);
        if (lo == cur) {
            run++;
        } else {
            emit(s, cur, run);
            cur = lo;
            run = 1;
        }
        if (hi == cur) {
            run++;
        } else {
            emit(s, cur, run);
            cur = hi;
            run = 1;
        }
        if (s->overflow) return false;
    }
    emit(s, cur, run);
    return !s->overflow;
}

size_t pos_link_rle4_size(const uint8_t* packed, uint32_t w, uint32_t h) {
    Sink s = { NULL, 0, 0, false };
    return run_all(packed, w, h, &s) ? s.len : 0;
}

size_t pos_link_rle4_encode(const uint8_t* packed, uint32_t w, uint32_t h, uint8_t* out, size_t cap) {
    if (out == NULL) return 0;
    Sink s = { out, cap, 0, false };
    return run_all(packed, w, h, &s) ? s.len : 0;
}

bool pos_link_rle4_decode(const uint8_t* data, size_t len, uint32_t w, uint32_t h, uint8_t* pixels) {
    if (data == NULL || pixels == NULL) return false;
    const uint64_t total = (uint64_t)w * h;
    uint64_t pos = 0;
    size_t i = 0;
    while (i < len) {
        const uint8_t gray = data[i++];
        if (gray > 15u) return false;
        uint32_t run = 0;
        int shift = 0;
        int n = 0;
        for (;;) {
            if (i >= len || n >= 5) return false;
            const uint8_t b = data[i++];
            n++;
            run |= (uint32_t)(b & 0x7Fu) << shift;
            shift += 7;
            if ((b & 0x80u) == 0) break;
        }
        if (run == 0 || pos + run > total) return false;
        memset(pixels + pos, gray, run);
        pos += run;
    }
    return pos == total;
}

void pos_link_frame_header(uint8_t out[POS_LINK_FRAME_HEADER_BYTES], uint16_t w, uint16_t h, uint32_t frame_id,
                           uint8_t flags) {
    memcpy(out, "PLF1", 4);
    out[4] = (uint8_t)w;
    out[5] = (uint8_t)(w >> 8);
    out[6] = (uint8_t)h;
    out[7] = (uint8_t)(h >> 8);
    out[8] = (uint8_t)frame_id;
    out[9] = (uint8_t)(frame_id >> 8);
    out[10] = (uint8_t)(frame_id >> 16);
    out[11] = (uint8_t)(frame_id >> 24);
    out[12] = POS_LINK_FRAME_ENC_RLE4;
    out[13] = flags;
    out[14] = 0;
    out[15] = 0;
}
