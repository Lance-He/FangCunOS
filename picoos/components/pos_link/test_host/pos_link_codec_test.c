/*
 * Host tests: SHA-256 and the PLF1 / RLE4 frame (protocol §3.4).
 */
#include <stdlib.h>
#include <string.h>

#include "pos_link_auth.h"
#include "pos_link_codec.h"
#include "pos_link_sha256.h"
#include "pos_test.h"

static void hexof(const uint8_t* d, char* out) { pos_link_hex(d, 32, out); }

POS_TEST(sha256_known_vectors) {
    uint8_t d[32];
    char hex[65];
    pos_link_sha256("", 0, d);
    hexof(d, hex);
    POS_EXPECT(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
    pos_link_sha256("abc", 3, d);
    hexof(d, hex);
    POS_EXPECT(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
    const char* two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    pos_link_sha256(two, strlen(two), d);
    hexof(d, hex);
    POS_EXPECT(strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0);
}

POS_TEST(sha256_streaming_equals_one_shot) {
    static uint8_t buf[1000];
    for (int i = 0; i < 1000; i++) buf[i] = (uint8_t)(i * 7 + 3);
    uint8_t a[32], b[32];
    pos_link_sha256(buf, sizeof(buf), a);
    PosLinkSha256 c;
    pos_link_sha256_init(&c);
    for (size_t off = 0; off < sizeof(buf);) {
        const size_t n = (off % 3 == 0) ? 1 : 63;
        const size_t k = off + n > sizeof(buf) ? sizeof(buf) - off : n;
        pos_link_sha256_update(&c, buf + off, k);
        off += k;
    }
    pos_link_sha256_final(&c, b);
    POS_EXPECT(memcmp(a, b, 32) == 0);
    // one million 'a' (FIPS 180-2 test 3)
    static uint8_t mil[1000];
    memset(mil, 'a', sizeof(mil));
    pos_link_sha256_init(&c);
    for (int i = 0; i < 1000; i++) pos_link_sha256_update(&c, mil, sizeof(mil));
    pos_link_sha256_final(&c, b);
    char hex[65];
    hexof(b, hex);
    POS_EXPECT(strcmp(hex, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0") == 0);
}

static void set_px(uint8_t* packed, uint32_t w, uint32_t x, uint32_t y, uint8_t g) {
    uint8_t* b = &packed[(y * w + x) / 2];
    if (((y * w + x) & 1u) == 0) {
        *b = (uint8_t)((*b & 0xF0u) | g);
    } else {
        *b = (uint8_t)((*b & 0x0Fu) | (uint8_t)(g << 4));
    }
}

static bool roundtrip(const uint8_t* packed, uint32_t w, uint32_t h, size_t* enc_len) {
    const size_t n = pos_link_rle4_size(packed, w, h);
    uint8_t* enc = malloc(n + 1);
    uint8_t* px = malloc((size_t)w * h);
    bool ok = enc != NULL && px != NULL && n > 0;
    if (ok) ok = pos_link_rle4_encode(packed, w, h, enc, n) == n;
    if (ok) ok = pos_link_rle4_encode(packed, w, h, enc, n - 1) == 0;  // too small
    if (ok) ok = pos_link_rle4_decode(enc, n, w, h, px);
    for (uint32_t i = 0; ok && i < w * h; i++) {
        const uint8_t b = packed[i / 2];
        ok = px[i] == ((i & 1u) ? (b >> 4) : (b & 0x0Fu));
    }
    // Adjacent records never share a gray.
    for (size_t i = 0, prev = 99; ok && i < n;) {
        ok = enc[i] != prev;
        prev = enc[i++];
        while (i < n && (enc[i] & 0x80u)) i++;
        i++;
    }
    if (enc_len != NULL) *enc_len = n;
    free(enc);
    free(px);
    return ok;
}

POS_TEST(rle4_white_screen_is_one_record) {
    const uint32_t w = 684, h = 1216;
    uint8_t* packed = malloc(w / 2 * h);
    POS_REQUIRE(packed != NULL);
    memset(packed, 0xFF, w / 2 * h);
    size_t n = 0;
    POS_EXPECT(roundtrip(packed, w, h, &n));
    // 831744 = 0x0CB100 -> LEB128 3 bytes
    POS_EXPECT_EQ_INT(n, 4);
    uint8_t enc[8];
    POS_EXPECT_EQ_INT(pos_link_rle4_encode(packed, w, h, enc, sizeof(enc)), 4);
    POS_EXPECT_EQ_INT(enc[0], 15);
    POS_EXPECT_EQ_INT(enc[1], 0x80);
    POS_EXPECT_EQ_INT(enc[2], 0xE2);
    POS_EXPECT_EQ_INT(enc[3], 0x32);
    free(packed);
}

POS_TEST(rle4_patterns_roundtrip) {
    const uint32_t w = 684, h = 1216;
    uint8_t* packed = calloc(w / 2 * h, 1);
    POS_REQUIRE(packed != NULL);
    // UI-like: white with a black box, a grey bar, single pixels on odd and even columns.
    memset(packed, 0xFF, w / 2 * h);
    for (uint32_t y = 100; y < 300; y++)
        for (uint32_t x = 40; x < 640; x++) set_px(packed, w, x, y, 0);
    for (uint32_t x = 0; x < w; x++) set_px(packed, w, x, 500, 8);
    set_px(packed, w, 1, 0, 3);
    set_px(packed, w, 2, 0, 3);
    set_px(packed, w, w - 1, h - 1, 0);
    size_t n = 0;
    POS_EXPECT(roundtrip(packed, w, h, &n));
    POS_EXPECT(n < 2000);  // ~2 records per box row: a UI frame stays small
    // Worst case: every pixel differs from its neighbour.
    memset(packed, 0xF0, w / 2 * h);
    POS_EXPECT(roundtrip(packed, w, h, &n));
    POS_EXPECT_EQ_INT(n, (size_t)w * h * 2);
    // Pseudo-random grays.
    uint32_t r = 12345;
    for (uint32_t i = 0; i < w / 2 * h; i++) {
        r = r * 1103515245u + 12345u;
        packed[i] = (uint8_t)(r >> 24);
    }
    POS_EXPECT(roundtrip(packed, w, h, &n));
    free(packed);
}

POS_TEST(rle4_small_and_bad_arguments) {
    uint8_t packed[2] = { 0x21, 0x43 };  // pixels 1 2 3 4
    uint8_t enc[16];
    POS_EXPECT_EQ_INT(pos_link_rle4_encode(packed, 4, 1, enc, sizeof(enc)), 8);
    POS_EXPECT_EQ_INT(enc[0], 1);
    POS_EXPECT_EQ_INT(enc[1], 1);
    POS_EXPECT_EQ_INT(enc[6], 4);
    POS_EXPECT_EQ_INT(pos_link_rle4_size(packed, 3, 1), 0);  // odd width
    POS_EXPECT_EQ_INT(pos_link_rle4_size(NULL, 4, 1), 0);
    POS_EXPECT_EQ_INT(pos_link_rle4_size(packed, 0, 1), 0);
}

POS_TEST(rle4_decoder_rejects_bad_streams) {
    uint8_t px[8];
    const uint8_t ok[] = { 5, 8 };
    POS_EXPECT(pos_link_rle4_decode(ok, sizeof(ok), 4, 2, px));
    const uint8_t short_sum[] = { 5, 7 };
    POS_EXPECT(!pos_link_rle4_decode(short_sum, sizeof(short_sum), 4, 2, px));
    const uint8_t long_sum[] = { 5, 9 };
    POS_EXPECT(!pos_link_rle4_decode(long_sum, sizeof(long_sum), 4, 2, px));
    const uint8_t gray16[] = { 16, 8 };
    POS_EXPECT(!pos_link_rle4_decode(gray16, sizeof(gray16), 4, 2, px));
    const uint8_t zero_run[] = { 1, 0, 2, 8 };
    POS_EXPECT(!pos_link_rle4_decode(zero_run, sizeof(zero_run), 4, 2, px));
    const uint8_t leb6[] = { 1, 0x88, 0x80, 0x80, 0x80, 0x80, 0x00 };
    POS_EXPECT(!pos_link_rle4_decode(leb6, sizeof(leb6), 4, 2, px));
    const uint8_t cut[] = { 1, 0x88 };
    POS_EXPECT(!pos_link_rle4_decode(cut, sizeof(cut), 4, 2, px));
}

POS_TEST(frame_header_layout) {
    uint8_t h[POS_LINK_FRAME_HEADER_BYTES];
    memset(h, 0xAA, sizeof(h));
    pos_link_frame_header(h, 684, 1216, 0x01020304u, POS_LINK_FRAME_FLAG_LOCKED | POS_LINK_FRAME_FLAG_APP);
    POS_EXPECT(memcmp(h, "PLF1", 4) == 0);
    POS_EXPECT_EQ_INT(h[4] | (h[5] << 8), 684);
    POS_EXPECT_EQ_INT(h[6] | (h[7] << 8), 1216);
    POS_EXPECT_EQ_INT(h[8], 4);
    POS_EXPECT_EQ_INT(h[11], 1);
    POS_EXPECT_EQ_INT(h[12], 1);
    POS_EXPECT_EQ_INT(h[13], 3);
    POS_EXPECT_EQ_INT(h[14], 0);
    POS_EXPECT_EQ_INT(h[15], 0);
}

static const PosTestCase k_cases[] = {
    POS_CASE(sha256_known_vectors),       POS_CASE(sha256_streaming_equals_one_shot),
    POS_CASE(rle4_white_screen_is_one_record), POS_CASE(rle4_patterns_roundtrip),
    POS_CASE(rle4_small_and_bad_arguments), POS_CASE(rle4_decoder_rejects_bad_streams),
    POS_CASE(frame_header_layout),
};
const PosTestSuite pos_link_suite_codec = POS_SUITE("codec", k_cases);
