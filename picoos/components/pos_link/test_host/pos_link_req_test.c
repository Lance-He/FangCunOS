/*
 * Host tests: request bodies (pair, input, OTA) and the OTA / staging sessions.
 */
#include <string.h>

#include "pos_link_req.h"
#include "pos_test.h"

#define P(s) (s), strlen(s)

POS_TEST(pair_request_body) {
    char host[33];
    POS_EXPECT(pos_link_parse_pair_request(P("{\"host\":\"DESKTOP-ABC\"}"), host));
    POS_EXPECT(strcmp(host, "DESKTOP-ABC") == 0);
    POS_EXPECT(pos_link_parse_pair_request(P("{\"host\":\"\xE6\x88\x91\xE7\x9A\x84PC\\n\"}"), host));
    POS_EXPECT(strcmp(host, "??PC?") == 0);  // non-ASCII and control characters filtered
    POS_EXPECT(pos_link_parse_pair_request(P("{\"host\":\"01234567890123456789012345678901\"}"), host));
    POS_EXPECT_EQ_INT(strlen(host), 32);
    POS_EXPECT(!pos_link_parse_pair_request(P("{\"host\":\"012345678901234567890123456789012\"}"), host));
    POS_EXPECT(!pos_link_parse_pair_request(P("{\"host\":\"\"}"), host));
    POS_EXPECT(!pos_link_parse_pair_request(P("{\"host\":5}"), host));
    POS_EXPECT(!pos_link_parse_pair_request(P("{}"), host));
    POS_EXPECT(!pos_link_parse_pair_request(P("[\"host\"]"), host));
    POS_EXPECT(!pos_link_parse_pair_request(P("{\"host\":"), host));
    POS_EXPECT(!pos_link_parse_pair_request(NULL, 0, host));
}

POS_TEST(pair_confirm_body) {
    char id[17], code[7];
    POS_EXPECT(pos_link_parse_pair_confirm(P("{\"pair_id\":\"0123456789abcdef\",\"code\":\"012345\"}"), id, code));
    POS_EXPECT(strcmp(id, "0123456789abcdef") == 0);
    POS_EXPECT(strcmp(code, "012345") == 0);
    POS_EXPECT(!pos_link_parse_pair_confirm(P("{\"pair_id\":\"0123456789ABCDEF\",\"code\":\"012345\"}"), id, code));
    POS_EXPECT(!pos_link_parse_pair_confirm(P("{\"pair_id\":\"0123456789abcdef\",\"code\":\"12345\"}"), id, code));
    POS_EXPECT(!pos_link_parse_pair_confirm(P("{\"pair_id\":\"0123456789abcdef\",\"code\":\"1234a6\"}"), id, code));
    POS_EXPECT(!pos_link_parse_pair_confirm(P("{\"pair_id\":\"0123456789abcdef\",\"code\":123456}"), id, code));
}

POS_TEST(input_body) {
    PosLinkInput in;
    POS_EXPECT(pos_link_parse_input(P("{\"kind\":\"key\",\"key\":\"left\",\"long\":false}"), 684, 1216, &in));
    POS_EXPECT_EQ_INT(in.kind, PosLinkInputKey);
    POS_EXPECT_EQ_INT(in.key, 1);
    POS_EXPECT(!in.long_press);
    POS_EXPECT(pos_link_parse_input(P("{\"kind\":\"key\",\"key\":\"right\",\"long\":true}"), 684, 1216, &in));
    POS_EXPECT_EQ_INT(in.key, 3);
    POS_EXPECT(in.long_press);
    POS_EXPECT(pos_link_parse_input(P("{\"kind\":\"key\",\"key\":\"middle\"}"), 684, 1216, &in));
    POS_EXPECT_EQ_INT(in.key, 2);
    POS_EXPECT(!pos_link_parse_input(P("{\"kind\":\"key\",\"key\":\"up\"}"), 684, 1216, &in));
    POS_EXPECT(!pos_link_parse_input(P("{\"kind\":\"key\",\"key\":\"left\",\"long\":1}"), 684, 1216, &in));
    POS_EXPECT(pos_link_parse_input(P("{\"kind\":\"tap\",\"x\":100,\"y\":200}"), 684, 1216, &in));
    POS_EXPECT_EQ_INT(in.kind, PosLinkInputTap);
    POS_EXPECT_EQ_INT(in.x, 100);
    POS_EXPECT_EQ_INT(in.y, 200);
    POS_EXPECT(pos_link_parse_input(P("{\"kind\":\"tap\",\"x\":683,\"y\":1215}"), 684, 1216, &in));
    POS_EXPECT(pos_link_parse_input(P("{\"kind\":\"tap\",\"x\":0,\"y\":0}"), 684, 1216, &in));
    POS_EXPECT(!pos_link_parse_input(P("{\"kind\":\"tap\",\"x\":684,\"y\":0}"), 684, 1216, &in));
    POS_EXPECT(!pos_link_parse_input(P("{\"kind\":\"tap\",\"x\":0,\"y\":1216}"), 684, 1216, &in));
    POS_EXPECT(!pos_link_parse_input(P("{\"kind\":\"tap\",\"x\":-1,\"y\":0}"), 684, 1216, &in));
    POS_EXPECT(!pos_link_parse_input(P("{\"kind\":\"tap\",\"x\":1.5,\"y\":0}"), 684, 1216, &in));
    POS_EXPECT(!pos_link_parse_input(P("{\"kind\":\"tap\",\"x\":\"1\",\"y\":0}"), 684, 1216, &in));
    POS_EXPECT(!pos_link_parse_input(P("{\"kind\":\"swipe\"}"), 684, 1216, &in));
}

#define SHA "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"

POS_TEST(ota_begin_body) {
    PosLinkOtaReq r;
    POS_EXPECT(pos_link_parse_ota_begin(P("{\"size\":2262768,\"sha256\":\"" SHA "\",\"version\":\"0.4.0\"}"), &r));
    POS_EXPECT_EQ_INT(r.size, 2262768);
    POS_EXPECT_EQ_INT(r.sha256[0], 0xe3);
    POS_EXPECT_EQ_INT(r.sha256[31], 0x55);
    POS_EXPECT(strcmp(r.version, "0.4.0") == 0);
    // Upper-case digest accepted; huge size saturates (the size check answers 413).
    POS_EXPECT(pos_link_parse_ota_begin(
        P("{\"size\":99999999999,\"sha256\":\"E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855\","
          "\"version\":\"1\"}"),
        &r));
    POS_EXPECT(r.size == UINT32_MAX);
    POS_EXPECT(!pos_link_parse_ota_begin(P("{\"size\":0,\"sha256\":\"" SHA "\",\"version\":\"1\"}"), &r));
    POS_EXPECT(!pos_link_parse_ota_begin(P("{\"size\":-5,\"sha256\":\"" SHA "\",\"version\":\"1\"}"), &r));
    POS_EXPECT(!pos_link_parse_ota_begin(P("{\"size\":1.5,\"sha256\":\"" SHA "\",\"version\":\"1\"}"), &r));
    POS_EXPECT(!pos_link_parse_ota_begin(P("{\"size\":\"5\",\"sha256\":\"" SHA "\",\"version\":\"1\"}"), &r));
    POS_EXPECT(!pos_link_parse_ota_begin(P("{\"size\":5,\"sha256\":\"e3b0\",\"version\":\"1\"}"), &r));
    POS_EXPECT(!pos_link_parse_ota_begin(P("{\"size\":5,\"sha256\":\"" SHA "0\",\"version\":\"1\"}"), &r));
    POS_EXPECT(!pos_link_parse_ota_begin(P("{\"size\":5,\"sha256\":\"" SHA "\",\"version\":\"\"}"), &r));
    POS_EXPECT(!pos_link_parse_ota_begin(P("{\"size\":5,\"sha256\":\"" SHA "\"}"), &r));
    POS_EXPECT(!pos_link_parse_ota_begin(
        P("{\"size\":5,\"sha256\":\"" SHA "\",\"version\":\"012345678901234567890123\"}"), &r));
    POS_EXPECT(pos_link_parse_ota_begin(P("{\"size\":5,\"sha256\":\"" SHA "\",\"version\":\"v\\u00e9\"}"), &r));
    POS_EXPECT(strcmp(r.version, "v?") == 0);
}

POS_TEST(body_size_limit) {
    char big[POS_LINK_BODY_MAX + 64];
    memset(big, ' ', sizeof(big));
    memcpy(big, "{\"host\":\"a\"}", 12);
    char host[33];
    POS_EXPECT(pos_link_parse_pair_request(big, POS_LINK_BODY_MAX, host));
    POS_EXPECT(!pos_link_parse_pair_request(big, POS_LINK_BODY_MAX + 1, host));
}

POS_TEST(ota_session_rules) {
    PosLinkOta o;
    memset(&o, 0, sizeof(o));
    POS_EXPECT(!pos_link_ota_match(&o, "0123456789abcdef", 0xFFu));
    o.state = PosLinkOtaOpen;
    strcpy(o.id, "0123456789abcdef");
    o.last_ms = 1000;
    POS_EXPECT(pos_link_ota_match(&o, "0123456789abcdef", 1u << PosLinkOtaOpen));
    POS_EXPECT(!pos_link_ota_match(&o, "0123456789abcdef", 1u << PosLinkOtaDone));
    POS_EXPECT(!pos_link_ota_match(&o, "0123456789abcdee", 1u << PosLinkOtaOpen));
    POS_EXPECT(!pos_link_ota_match(&o, "0123", 1u << PosLinkOtaOpen));
    POS_EXPECT(!pos_link_ota_idle(&o, 1000 + POS_LINK_OTA_IDLE_MS - 1));
    POS_EXPECT(pos_link_ota_idle(&o, 1000 + POS_LINK_OTA_IDLE_MS));
    o.state = PosLinkOtaWriting;
    POS_EXPECT(!pos_link_ota_idle(&o, 1000 + POS_LINK_OTA_IDLE_MS * 2));
    o.state = PosLinkOtaDone;
    POS_EXPECT(pos_link_ota_idle(&o, 1000 + POS_LINK_OTA_IDLE_MS));
}

POS_TEST(stage_sessions) {
    PosLinkStages t;
    memset(&t, 0, sizeof(t));
    const int a = pos_link_stage_put_begin(&t, "sketch", 1, 0);
    POS_REQUIRE(a >= 0);
    const int a2 = pos_link_stage_put_begin(&t, "sketch", 1, 10);  // parallel files of one app are fine
    POS_EXPECT_EQ_INT(a2, a);
    POS_EXPECT_EQ_INT(pos_link_stage_claim(&t, "sketch", 1), -1);  // writers running
    pos_link_stage_put_end(&t, a, 20);
    pos_link_stage_put_end(&t, a, 30);
    const int c = pos_link_stage_claim(&t, "sketch", 1);
    POS_EXPECT_EQ_INT(c, a);
    POS_EXPECT_EQ_INT(pos_link_stage_put_begin(&t, "sketch", 1, 40), -1);  // committing
    POS_EXPECT_EQ_INT(pos_link_stage_claim(&t, "sketch", 1), -1);
    pos_link_stage_drop(&t, c);
    POS_EXPECT(pos_link_stage_put_begin(&t, "sketch", 1, 50) >= 0);
    // No session yet (e.g. after a restart): claim makes one.
    const int d = pos_link_stage_claim(&t, "hello", 1);
    POS_EXPECT(d >= 0 && d != a);
    // A failed commit gives the claim back; the session stays and expires later.
    pos_link_stage_unclaim(&t, d, 100);
    POS_EXPECT(pos_link_stage_put_begin(&t, "hello", 1, 110) == d);
    pos_link_stage_put_end(&t, d, 120);
    char gone[65];
    POS_EXPECT(!pos_link_stage_take_expired(&t, 120 + POS_LINK_STAGE_IDLE_MS - 1, gone));
    POS_EXPECT_EQ_INT(pos_link_stage_claim(&t, "hello", 1), d);
    pos_link_stage_drop(&t, d);
    // Table full.
    POS_EXPECT(pos_link_stage_put_begin(&t, "b", 1, 0) >= 0);
    POS_EXPECT(pos_link_stage_put_begin(&t, "c", 1, 0) >= 0);
    POS_EXPECT(pos_link_stage_put_begin(&t, "d", 1, 0) >= 0);
    POS_EXPECT_EQ_INT(pos_link_stage_put_begin(&t, "e", 1, 0), -1);
    POS_EXPECT_EQ_INT(pos_link_stage_claim(&t, "e", 1), -1);
}

POS_TEST(stage_expiry) {
    PosLinkStages t;
    memset(&t, 0, sizeof(t));
    const int a = pos_link_stage_put_begin(&t, "sketch", 1, 1000);
    char dir[65];
    POS_EXPECT(!pos_link_stage_take_expired(&t, 1000 + POS_LINK_STAGE_IDLE_MS * 2, dir));  // writer active
    pos_link_stage_put_end(&t, a, 2000);
    POS_EXPECT(!pos_link_stage_take_expired(&t, 2000 + POS_LINK_STAGE_IDLE_MS - 1, dir));
    POS_EXPECT(pos_link_stage_take_expired(&t, 2000 + POS_LINK_STAGE_IDLE_MS, dir));
    POS_EXPECT(strcmp(dir, "sketch") == 0);
    POS_EXPECT(!pos_link_stage_take_expired(&t, 2000 + POS_LINK_STAGE_IDLE_MS, dir));
}

POS_TEST(printable_copy) {
    char out[8];
    POS_EXPECT_EQ_INT(pos_link_printable(out, sizeof(out), "abc", 32), 3);
    POS_EXPECT(strcmp(out, "abc") == 0);
    POS_EXPECT_EQ_INT(pos_link_printable(out, sizeof(out), "abcdefghij", 32), 7);
    POS_EXPECT(strcmp(out, "abcdefg") == 0);
    POS_EXPECT_EQ_INT(pos_link_printable(out, sizeof(out), "abcdef", 2), 2);
    pos_link_printable(out, sizeof(out), "\x7F\xFF" "a", 32);
    POS_EXPECT(strcmp(out, "??a") == 0);
    pos_link_printable(out, sizeof(out), NULL, 32);
    POS_EXPECT(strcmp(out, "") == 0);
}

POS_TEST(stage_belongs_to_one_computer) {
    PosLinkStages t;
    memset(&t, 0, sizeof(t));
    const char* dir = "com.picoos.sketch.with.a.long.id.0123456789012345678901234567890";  // 64
    POS_REQUIRE(strlen(dir) == 64);
    const int a = pos_link_stage_put_begin(&t, dir, 0, 0);
    POS_REQUIRE(a >= 0);
    pos_link_stage_put_end(&t, a, 10);
    POS_EXPECT_EQ_INT(pos_link_stage_put_begin(&t, dir, 2, 20), -1);  // another computer: 409 busy
    POS_EXPECT_EQ_INT(pos_link_stage_claim(&t, dir, 2), -1);
    POS_EXPECT_EQ_INT(pos_link_stage_put_begin(&t, dir, 0, 30), a);   // the owner goes on
    pos_link_stage_put_end(&t, a, 40);
    POS_EXPECT_EQ_INT(pos_link_stage_claim(&t, dir, 0), a);
    pos_link_stage_drop(&t, a);
    POS_EXPECT(pos_link_stage_put_begin(&t, dir, 2, 50) >= 0);        // free again after the session
    char gone[65];
    POS_EXPECT(pos_link_stage_take_expired(&t, 50 + POS_LINK_STAGE_IDLE_MS * 2, gone) == false);  // writer active
    char too_long[70];
    memset(too_long, 'a', 65);
    too_long[65] = '\0';
    POS_EXPECT_EQ_INT(pos_link_stage_put_begin(&t, too_long, 0, 0), -1);
}

static const PosTestCase k_cases[] = {
    POS_CASE(pair_request_body), POS_CASE(pair_confirm_body), POS_CASE(input_body),
    POS_CASE(ota_begin_body),    POS_CASE(body_size_limit),   POS_CASE(ota_session_rules),
    POS_CASE(stage_sessions),    POS_CASE(stage_expiry),      POS_CASE(printable_copy),
    POS_CASE(stage_belongs_to_one_computer),
};
const PosTestSuite pos_link_suite_req = POS_SUITE("req", k_cases);
