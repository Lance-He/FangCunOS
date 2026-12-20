/*
 * Host tests: tokens, paired hosts, pairing state machine, rate limits.
 */
#include <string.h>

#include "fc_link_auth.h"
#include "fc_test.h"

static void fill(uint8_t* p, size_t n, uint8_t seed) {
    for (size_t i = 0; i < n; i++) p[i] = (uint8_t)(seed + i * 13);
}

FC_TEST(token_format_and_hash) {
    uint8_t tok[16];
    fill(tok, sizeof(tok), 0xA0);
    char hex[33];
    fc_link_hex(tok, 16, hex);
    FC_EXPECT_EQ_INT(strlen(hex), 32);
    for (int i = 0; i < 32; i++) FC_EXPECT((hex[i] >= '0' && hex[i] <= '9') || (hex[i] >= 'a' && hex[i] <= 'f'));
    uint8_t back[16];
    FC_EXPECT(fc_link_unhex(hex, back, 16));
    FC_EXPECT(memcmp(back, tok, 16) == 0);
    FC_EXPECT(!fc_link_unhex("0g", back, 1));
    FC_EXPECT(!fc_link_unhex("001", back, 1));
    uint8_t h1[32], h2[32];
    fc_link_token_hash(tok, h1);
    tok[15] ^= 1;
    fc_link_token_hash(tok, h2);
    FC_EXPECT(memcmp(h1, h2, 32) != 0);
    // SHA-256 of 16 zero bytes
    uint8_t zero[16] = { 0 };
    fc_link_token_hash(zero, h1);
    char full[65];
    fc_link_hex(h1, 32, full);
    FC_EXPECT(strcmp(full, "374708fff7719dd5979ec875d56cd2286f6d3cf7ec317a3b25632aab28ec37bb") == 0);
}

FC_TEST(constant_time_compare) {
    uint8_t a[32], b[32];
    fill(a, 32, 1);
    memcpy(b, a, 32);
    FC_EXPECT(fc_link_ct_equal(a, b, 32));
    b[0] ^= 0x80;
    FC_EXPECT(!fc_link_ct_equal(a, b, 32));
    b[0] ^= 0x80;
    b[31] ^= 0x01;
    FC_EXPECT(!fc_link_ct_equal(a, b, 32));
    FC_EXPECT(fc_link_ct_equal(a, b, 0));
}

FC_TEST(hosts_add_find_evict) {
    FcLinkHosts t;
    fc_link_hosts_clear(&t);
    uint8_t h[6][32];
    for (int i = 0; i < 6; i++) fill(h[i], 32, (uint8_t)(i * 31 + 1));
    FC_EXPECT_EQ_INT(fc_link_hosts_count(&t), 0);
    FC_EXPECT_EQ_INT(fc_link_hosts_find(&t, h[0]), -1);
    int s[4];
    for (int i = 0; i < 4; i++) s[i] = fc_link_hosts_add(&t, "pc", h[i]);
    FC_EXPECT_EQ_INT(fc_link_hosts_count(&t), 4);
    for (int i = 0; i < 4; i++) FC_EXPECT_EQ_INT(fc_link_hosts_find(&t, h[i]), s[i]);
    // Host 0 used again -> host 1 is now the least recently used.
    fc_link_hosts_touch(&t, s[0]);
    const int s4 = fc_link_hosts_add(&t, "new", h[4]);
    FC_EXPECT_EQ_INT(s4, s[1]);
    FC_EXPECT_EQ_INT(fc_link_hosts_find(&t, h[1]), -1);
    FC_EXPECT_EQ_INT(fc_link_hosts_find(&t, h[0]), s[0]);
    FC_EXPECT_EQ_INT(fc_link_hosts_count(&t), 4);
    FC_EXPECT(strcmp(t.h[s4].name, "new") == 0);
    fc_link_hosts_remove(&t, s[2]);
    FC_EXPECT_EQ_INT(fc_link_hosts_count(&t), 3);
    FC_EXPECT_EQ_INT(fc_link_hosts_find(&t, h[2]), -1);
    FC_EXPECT_EQ_INT(fc_link_hosts_add(&t, "x", h[5]), s[2]);  // free slot first
    // A removed (zeroed) slot never matches an all-zero hash.
    uint8_t zero[32] = { 0 };
    fc_link_hosts_remove(&t, s[3]);
    FC_EXPECT_EQ_INT(fc_link_hosts_find(&t, zero), -1);
}

FC_TEST(hosts_long_name_is_cut) {
    FcLinkHosts t;
    fc_link_hosts_clear(&t);
    uint8_t h[32];
    fill(h, 32, 9);
    const int s = fc_link_hosts_add(&t, "0123456789012345678901234567890123456789", h);
    FC_EXPECT_EQ_INT(strlen(t.h[s].name), 32);
}

FC_TEST(hosts_blob_roundtrip) {
    FcLinkHosts t, u;
    fc_link_hosts_clear(&t);
    uint8_t h[3][32];
    for (int i = 0; i < 3; i++) fill(h[i], 32, (uint8_t)(i + 50));
    fc_link_hosts_add(&t, "DESKTOP-1", h[0]);
    fc_link_hosts_add(&t, "laptop", h[1]);
    fc_link_hosts_add(&t, "mac", h[2]);
    fc_link_hosts_remove(&t, 1);
    fc_link_hosts_touch(&t, 0);
    uint8_t blob[FC_LINK_HOSTS_BLOB_BYTES];
    fc_link_hosts_pack(&t, blob);
    FC_EXPECT(fc_link_hosts_unpack(&u, blob, sizeof(blob)));
    FC_EXPECT_EQ_INT(fc_link_hosts_count(&u), 2);
    FC_EXPECT_EQ_INT(fc_link_hosts_find(&u, h[0]), 0);
    FC_EXPECT_EQ_INT(fc_link_hosts_find(&u, h[2]), 2);
    FC_EXPECT_EQ_INT(fc_link_hosts_find(&u, h[1]), -1);
    FC_EXPECT(strcmp(u.h[0].name, "DESKTOP-1") == 0);
    FC_EXPECT_EQ_INT(u.seq, t.seq);
    FC_EXPECT_EQ_INT(u.h[0].seq, t.h[0].seq);
    // The blob holds no token, only hashes: the plain token bytes never appear.
    blob[0] = 'X';
    FC_EXPECT(!fc_link_hosts_unpack(&u, blob, sizeof(blob)));
    FC_EXPECT_EQ_INT(fc_link_hosts_count(&u), 0);
    FC_EXPECT(!fc_link_hosts_unpack(&u, blob, sizeof(blob) - 1));
    FC_EXPECT(!fc_link_hosts_unpack(&u, NULL, 0));
}

FC_TEST(rate_limit_window) {
    FcLinkRate r;
    memset(&r, 0, sizeof(r));
    for (int i = 0; i < 5; i++) FC_EXPECT(fc_link_rate_allow(&r, 1000u + (uint32_t)i * 1000u, 5, 60000));
    FC_EXPECT(!fc_link_rate_allow(&r, 30000, 5, 60000));
    FC_EXPECT(!fc_link_rate_allow(&r, 60999, 5, 60000));
    FC_EXPECT(fc_link_rate_allow(&r, 61000, 5, 60000));   // the first one left the window
    FC_EXPECT(!fc_link_rate_allow(&r, 61001, 5, 60000));
    // Wrapping clock.
    memset(&r, 0, sizeof(r));
    FC_EXPECT(fc_link_rate_allow(&r, 0xFFFFFF00u, 1, 1000));
    FC_EXPECT(!fc_link_rate_allow(&r, 0x00000100u, 1, 1000));
    FC_EXPECT(fc_link_rate_allow(&r, 0x00000400u, 1, 1000));
    // 5 per second for discovery.
    memset(&r, 0, sizeof(r));
    int ok = 0;
    for (int i = 0; i < 20; i++) ok += fc_link_rate_allow(&r, 5000u + (uint32_t)i * 10u, 5, 1000) ? 1 : 0;
    FC_EXPECT_EQ_INT(ok, 5);
}

static void begin(FcLinkPair* p, uint32_t now) {
    uint8_t rnd[16];
    fill(rnd, 16, 77);
    fc_link_pair_begin(p, now, "my-pc", rnd);
}

FC_TEST(pair_code_and_id_format) {
    FcLinkPair p;
    begin(&p, 100);
    FC_EXPECT(p.active);
    FC_EXPECT_EQ_INT(strlen(p.pair_id), 16);
    FC_EXPECT_EQ_INT(strlen(p.code), 6);
    for (int i = 0; i < 6; i++) FC_EXPECT(p.code[i] >= '0' && p.code[i] <= '9');
    FC_EXPECT(strcmp(p.host, "my-pc") == 0);
    uint8_t rnd[16] = { 0 };
    fc_link_pair_begin(&p, 0, "x", rnd);
    FC_EXPECT(strcmp(p.code, "000000") == 0);  // leading zeros kept
    FC_EXPECT(strcmp(p.pair_id, "0000000000000000") == 0);
}

FC_TEST(pair_right_code) {
    FcLinkPair p;
    begin(&p, 100);
    char id[17], code[7];
    strcpy(id, p.pair_id);
    strcpy(code, p.code);
    FC_EXPECT(fc_link_pair_open(&p, 200));
    FC_EXPECT_EQ_INT(fc_link_pair_confirm(&p, 200, id, code), FcLinkPairOk);
    FC_EXPECT(!p.active);
    FC_EXPECT_EQ_INT(fc_link_pair_confirm(&p, 300, id, code), FcLinkPairExpired);  // used once only
}

FC_TEST(pair_three_wrong_codes_void) {
    FcLinkPair p;
    begin(&p, 100);
    char id[17], code[7], bad[7];
    strcpy(id, p.pair_id);
    strcpy(code, p.code);
    strcpy(bad, code);
    bad[0] = bad[0] == '9' ? '0' : (char)(bad[0] + 1);
    FC_EXPECT_EQ_INT(fc_link_pair_confirm(&p, 200, id, bad), FcLinkPairWrong);
    FC_EXPECT_EQ_INT(fc_link_pair_confirm(&p, 300, id, bad), FcLinkPairWrong);
    FC_EXPECT(p.active);
    FC_EXPECT_EQ_INT(fc_link_pair_confirm(&p, 400, id, bad), FcLinkPairWrong);
    FC_EXPECT(!p.active);
    FC_EXPECT_EQ_INT(fc_link_pair_confirm(&p, 500, id, code), FcLinkPairExpired);
}

FC_TEST(pair_expiry_and_unknown_id) {
    FcLinkPair p;
    begin(&p, 0xFFFF0000u);  // across the wrap
    char id[17], code[7];
    strcpy(id, p.pair_id);
    strcpy(code, p.code);
    FC_EXPECT(!fc_link_pair_timed_out(&p, 0xFFFF0000u + FC_LINK_PAIR_TTL_MS - 1));
    FC_EXPECT(fc_link_pair_timed_out(&p, 0xFFFF0000u + FC_LINK_PAIR_TTL_MS));
    FC_EXPECT(!fc_link_pair_open(&p, 0xFFFF0000u + FC_LINK_PAIR_TTL_MS));
    FC_EXPECT_EQ_INT(fc_link_pair_confirm(&p, 0xFFFF0000u + FC_LINK_PAIR_TTL_MS, id, code), FcLinkPairExpired);
    FC_EXPECT(!p.active);
    begin(&p, 10);
    FC_EXPECT_EQ_INT(fc_link_pair_confirm(&p, 20, "ffffffffffffffff", p.code), FcLinkPairExpired);
    FC_EXPECT(p.active);  // someone else's id does not touch this session
    FC_EXPECT_EQ_INT(fc_link_pair_confirm(&p, 20, NULL, p.code), FcLinkPairExpired);
    FC_EXPECT_EQ_INT(fc_link_pair_confirm(&p, 20, p.pair_id, "12345"), FcLinkPairExpired);
    fc_link_pair_end(&p);
    FC_EXPECT(!fc_link_pair_open(&p, 20));
}

static const FcTestCase k_cases[] = {
    FC_CASE(token_format_and_hash), FC_CASE(constant_time_compare), FC_CASE(hosts_add_find_evict),
    FC_CASE(hosts_long_name_is_cut), FC_CASE(hosts_blob_roundtrip), FC_CASE(rate_limit_window),
    FC_CASE(pair_code_and_id_format), FC_CASE(pair_right_code),    FC_CASE(pair_three_wrong_codes_void),
    FC_CASE(pair_expiry_and_unknown_id),
};
const FcTestSuite fc_link_suite_auth = FC_SUITE("auth", k_cases);
