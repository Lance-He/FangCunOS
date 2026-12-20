/*
 * Host tests: tokens, paired hosts, pairing state machine, rate limits.
 */
#include <string.h>

#include "pos_link_auth.h"
#include "pos_test.h"

static void fill(uint8_t* p, size_t n, uint8_t seed) {
    for (size_t i = 0; i < n; i++) p[i] = (uint8_t)(seed + i * 13);
}

POS_TEST(token_format_and_hash) {
    uint8_t tok[16];
    fill(tok, sizeof(tok), 0xA0);
    char hex[33];
    pos_link_hex(tok, 16, hex);
    POS_EXPECT_EQ_INT(strlen(hex), 32);
    for (int i = 0; i < 32; i++) POS_EXPECT((hex[i] >= '0' && hex[i] <= '9') || (hex[i] >= 'a' && hex[i] <= 'f'));
    uint8_t back[16];
    POS_EXPECT(pos_link_unhex(hex, back, 16));
    POS_EXPECT(memcmp(back, tok, 16) == 0);
    POS_EXPECT(!pos_link_unhex("0g", back, 1));
    POS_EXPECT(!pos_link_unhex("001", back, 1));
    uint8_t h1[32], h2[32];
    pos_link_token_hash(tok, h1);
    tok[15] ^= 1;
    pos_link_token_hash(tok, h2);
    POS_EXPECT(memcmp(h1, h2, 32) != 0);
    // SHA-256 of 16 zero bytes
    uint8_t zero[16] = { 0 };
    pos_link_token_hash(zero, h1);
    char full[65];
    pos_link_hex(h1, 32, full);
    POS_EXPECT(strcmp(full, "374708fff7719dd5979ec875d56cd2286f6d3cf7ec317a3b25632aab28ec37bb") == 0);
}

POS_TEST(constant_time_compare) {
    uint8_t a[32], b[32];
    fill(a, 32, 1);
    memcpy(b, a, 32);
    POS_EXPECT(pos_link_ct_equal(a, b, 32));
    b[0] ^= 0x80;
    POS_EXPECT(!pos_link_ct_equal(a, b, 32));
    b[0] ^= 0x80;
    b[31] ^= 0x01;
    POS_EXPECT(!pos_link_ct_equal(a, b, 32));
    POS_EXPECT(pos_link_ct_equal(a, b, 0));
}

POS_TEST(hosts_add_find_evict) {
    PosLinkHosts t;
    pos_link_hosts_clear(&t);
    uint8_t h[6][32];
    for (int i = 0; i < 6; i++) fill(h[i], 32, (uint8_t)(i * 31 + 1));
    POS_EXPECT_EQ_INT(pos_link_hosts_count(&t), 0);
    POS_EXPECT_EQ_INT(pos_link_hosts_find(&t, h[0]), -1);
    int s[4];
    for (int i = 0; i < 4; i++) s[i] = pos_link_hosts_add(&t, "pc", h[i]);
    POS_EXPECT_EQ_INT(pos_link_hosts_count(&t), 4);
    for (int i = 0; i < 4; i++) POS_EXPECT_EQ_INT(pos_link_hosts_find(&t, h[i]), s[i]);
    // Host 0 used again -> host 1 is now the least recently used.
    pos_link_hosts_touch(&t, s[0]);
    const int s4 = pos_link_hosts_add(&t, "new", h[4]);
    POS_EXPECT_EQ_INT(s4, s[1]);
    POS_EXPECT_EQ_INT(pos_link_hosts_find(&t, h[1]), -1);
    POS_EXPECT_EQ_INT(pos_link_hosts_find(&t, h[0]), s[0]);
    POS_EXPECT_EQ_INT(pos_link_hosts_count(&t), 4);
    POS_EXPECT(strcmp(t.h[s4].name, "new") == 0);
    pos_link_hosts_remove(&t, s[2]);
    POS_EXPECT_EQ_INT(pos_link_hosts_count(&t), 3);
    POS_EXPECT_EQ_INT(pos_link_hosts_find(&t, h[2]), -1);
    POS_EXPECT_EQ_INT(pos_link_hosts_add(&t, "x", h[5]), s[2]);  // free slot first
    // A removed (zeroed) slot never matches an all-zero hash.
    uint8_t zero[32] = { 0 };
    pos_link_hosts_remove(&t, s[3]);
    POS_EXPECT_EQ_INT(pos_link_hosts_find(&t, zero), -1);
}

POS_TEST(hosts_long_name_is_cut) {
    PosLinkHosts t;
    pos_link_hosts_clear(&t);
    uint8_t h[32];
    fill(h, 32, 9);
    const int s = pos_link_hosts_add(&t, "0123456789012345678901234567890123456789", h);
    POS_EXPECT_EQ_INT(strlen(t.h[s].name), 32);
}

POS_TEST(hosts_blob_roundtrip) {
    PosLinkHosts t, u;
    pos_link_hosts_clear(&t);
    uint8_t h[3][32];
    for (int i = 0; i < 3; i++) fill(h[i], 32, (uint8_t)(i + 50));
    pos_link_hosts_add(&t, "DESKTOP-1", h[0]);
    pos_link_hosts_add(&t, "laptop", h[1]);
    pos_link_hosts_add(&t, "mac", h[2]);
    pos_link_hosts_remove(&t, 1);
    pos_link_hosts_touch(&t, 0);
    uint8_t blob[POS_LINK_HOSTS_BLOB_BYTES];
    pos_link_hosts_pack(&t, blob);
    POS_EXPECT(pos_link_hosts_unpack(&u, blob, sizeof(blob)));
    POS_EXPECT_EQ_INT(pos_link_hosts_count(&u), 2);
    POS_EXPECT_EQ_INT(pos_link_hosts_find(&u, h[0]), 0);
    POS_EXPECT_EQ_INT(pos_link_hosts_find(&u, h[2]), 2);
    POS_EXPECT_EQ_INT(pos_link_hosts_find(&u, h[1]), -1);
    POS_EXPECT(strcmp(u.h[0].name, "DESKTOP-1") == 0);
    POS_EXPECT_EQ_INT(u.seq, t.seq);
    POS_EXPECT_EQ_INT(u.h[0].seq, t.h[0].seq);
    // The blob holds no token, only hashes: the plain token bytes never appear.
    blob[0] = 'X';
    POS_EXPECT(!pos_link_hosts_unpack(&u, blob, sizeof(blob)));
    POS_EXPECT_EQ_INT(pos_link_hosts_count(&u), 0);
    POS_EXPECT(!pos_link_hosts_unpack(&u, blob, sizeof(blob) - 1));
    POS_EXPECT(!pos_link_hosts_unpack(&u, NULL, 0));
}

POS_TEST(rate_limit_window) {
    PosLinkRate r;
    memset(&r, 0, sizeof(r));
    for (int i = 0; i < 5; i++) POS_EXPECT(pos_link_rate_allow(&r, 1000u + (uint32_t)i * 1000u, 5, 60000));
    POS_EXPECT(!pos_link_rate_allow(&r, 30000, 5, 60000));
    POS_EXPECT(!pos_link_rate_allow(&r, 60999, 5, 60000));
    POS_EXPECT(pos_link_rate_allow(&r, 61000, 5, 60000));   // the first one left the window
    POS_EXPECT(!pos_link_rate_allow(&r, 61001, 5, 60000));
    // Wrapping clock.
    memset(&r, 0, sizeof(r));
    POS_EXPECT(pos_link_rate_allow(&r, 0xFFFFFF00u, 1, 1000));
    POS_EXPECT(!pos_link_rate_allow(&r, 0x00000100u, 1, 1000));
    POS_EXPECT(pos_link_rate_allow(&r, 0x00000400u, 1, 1000));
    // 5 per second for discovery.
    memset(&r, 0, sizeof(r));
    int ok = 0;
    for (int i = 0; i < 20; i++) ok += pos_link_rate_allow(&r, 5000u + (uint32_t)i * 10u, 5, 1000) ? 1 : 0;
    POS_EXPECT_EQ_INT(ok, 5);
}

static void begin(PosLinkPair* p, uint32_t now) {
    uint8_t rnd[16];
    fill(rnd, 16, 77);
    pos_link_pair_begin(p, now, "my-pc", rnd);
}

POS_TEST(pair_code_and_id_format) {
    PosLinkPair p;
    begin(&p, 100);
    POS_EXPECT(p.active);
    POS_EXPECT_EQ_INT(strlen(p.pair_id), 16);
    POS_EXPECT_EQ_INT(strlen(p.code), 6);
    for (int i = 0; i < 6; i++) POS_EXPECT(p.code[i] >= '0' && p.code[i] <= '9');
    POS_EXPECT(strcmp(p.host, "my-pc") == 0);
    uint8_t rnd[16] = { 0 };
    pos_link_pair_begin(&p, 0, "x", rnd);
    POS_EXPECT(strcmp(p.code, "000000") == 0);  // leading zeros kept
    POS_EXPECT(strcmp(p.pair_id, "0000000000000000") == 0);
}

POS_TEST(pair_right_code) {
    PosLinkPair p;
    begin(&p, 100);
    char id[17], code[7];
    strcpy(id, p.pair_id);
    strcpy(code, p.code);
    POS_EXPECT(pos_link_pair_open(&p, 200));
    POS_EXPECT_EQ_INT(pos_link_pair_confirm(&p, 200, id, code), PosLinkPairOk);
    POS_EXPECT(!p.active);
    POS_EXPECT_EQ_INT(pos_link_pair_confirm(&p, 300, id, code), PosLinkPairExpired);  // used once only
}

POS_TEST(pair_three_wrong_codes_void) {
    PosLinkPair p;
    begin(&p, 100);
    char id[17], code[7], bad[7];
    strcpy(id, p.pair_id);
    strcpy(code, p.code);
    strcpy(bad, code);
    bad[0] = bad[0] == '9' ? '0' : (char)(bad[0] + 1);
    POS_EXPECT_EQ_INT(pos_link_pair_confirm(&p, 200, id, bad), PosLinkPairWrong);
    POS_EXPECT_EQ_INT(pos_link_pair_confirm(&p, 300, id, bad), PosLinkPairWrong);
    POS_EXPECT(p.active);
    POS_EXPECT_EQ_INT(pos_link_pair_confirm(&p, 400, id, bad), PosLinkPairWrong);
    POS_EXPECT(!p.active);
    POS_EXPECT_EQ_INT(pos_link_pair_confirm(&p, 500, id, code), PosLinkPairExpired);
}

POS_TEST(pair_expiry_and_unknown_id) {
    PosLinkPair p;
    begin(&p, 0xFFFF0000u);  // across the wrap
    char id[17], code[7];
    strcpy(id, p.pair_id);
    strcpy(code, p.code);
    POS_EXPECT(!pos_link_pair_timed_out(&p, 0xFFFF0000u + POS_LINK_PAIR_TTL_MS - 1));
    POS_EXPECT(pos_link_pair_timed_out(&p, 0xFFFF0000u + POS_LINK_PAIR_TTL_MS));
    POS_EXPECT(!pos_link_pair_open(&p, 0xFFFF0000u + POS_LINK_PAIR_TTL_MS));
    POS_EXPECT_EQ_INT(pos_link_pair_confirm(&p, 0xFFFF0000u + POS_LINK_PAIR_TTL_MS, id, code), PosLinkPairExpired);
    POS_EXPECT(!p.active);
    begin(&p, 10);
    POS_EXPECT_EQ_INT(pos_link_pair_confirm(&p, 20, "ffffffffffffffff", p.code), PosLinkPairExpired);
    POS_EXPECT(p.active);  // someone else's id does not touch this session
    POS_EXPECT_EQ_INT(pos_link_pair_confirm(&p, 20, NULL, p.code), PosLinkPairExpired);
    POS_EXPECT_EQ_INT(pos_link_pair_confirm(&p, 20, p.pair_id, "12345"), PosLinkPairExpired);
    pos_link_pair_end(&p);
    POS_EXPECT(!pos_link_pair_open(&p, 20));
}

static const PosTestCase k_cases[] = {
    POS_CASE(token_format_and_hash), POS_CASE(constant_time_compare), POS_CASE(hosts_add_find_evict),
    POS_CASE(hosts_long_name_is_cut), POS_CASE(hosts_blob_roundtrip), POS_CASE(rate_limit_window),
    POS_CASE(pair_code_and_id_format), POS_CASE(pair_right_code),    POS_CASE(pair_three_wrong_codes_void),
    POS_CASE(pair_expiry_and_unknown_id),
};
const PosTestSuite pos_link_suite_auth = POS_SUITE("auth", k_cases);
