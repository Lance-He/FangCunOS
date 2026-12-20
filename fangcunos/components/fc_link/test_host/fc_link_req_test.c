/*
 * Host tests: request bodies (pair, input, OTA) and the OTA / staging sessions.
 */
#include <stdio.h>
#include <string.h>

#include "fc_link_req.h"
#include "fc_test.h"

#define P(s) (s), strlen(s)

FC_TEST(pair_request_body) {
    char host[33];
    FC_EXPECT(fc_link_parse_pair_request(P("{\"host\":\"DESKTOP-ABC\"}"), host));
    FC_EXPECT(strcmp(host, "DESKTOP-ABC") == 0);
    FC_EXPECT(fc_link_parse_pair_request(P("{\"host\":\"\xE6\x88\x91\xE7\x9A\x84PC\\n\"}"), host));
    FC_EXPECT(strcmp(host, "??PC?") == 0);  // non-ASCII and control characters filtered
    FC_EXPECT(fc_link_parse_pair_request(P("{\"host\":\"01234567890123456789012345678901\"}"), host));
    FC_EXPECT_EQ_INT(strlen(host), 32);
    FC_EXPECT(!fc_link_parse_pair_request(P("{\"host\":\"012345678901234567890123456789012\"}"), host));
    FC_EXPECT(!fc_link_parse_pair_request(P("{\"host\":\"\"}"), host));
    FC_EXPECT(!fc_link_parse_pair_request(P("{\"host\":5}"), host));
    FC_EXPECT(!fc_link_parse_pair_request(P("{}"), host));
    FC_EXPECT(!fc_link_parse_pair_request(P("[\"host\"]"), host));
    FC_EXPECT(!fc_link_parse_pair_request(P("{\"host\":"), host));
    FC_EXPECT(!fc_link_parse_pair_request(NULL, 0, host));
}

FC_TEST(pair_confirm_body) {
    char id[17], code[7];
    FC_EXPECT(fc_link_parse_pair_confirm(P("{\"pair_id\":\"0123456789abcdef\",\"code\":\"012345\"}"), id, code));
    FC_EXPECT(strcmp(id, "0123456789abcdef") == 0);
    FC_EXPECT(strcmp(code, "012345") == 0);
    FC_EXPECT(!fc_link_parse_pair_confirm(P("{\"pair_id\":\"0123456789ABCDEF\",\"code\":\"012345\"}"), id, code));
    FC_EXPECT(!fc_link_parse_pair_confirm(P("{\"pair_id\":\"0123456789abcdef\",\"code\":\"12345\"}"), id, code));
    FC_EXPECT(!fc_link_parse_pair_confirm(P("{\"pair_id\":\"0123456789abcdef\",\"code\":\"1234a6\"}"), id, code));
    FC_EXPECT(!fc_link_parse_pair_confirm(P("{\"pair_id\":\"0123456789abcdef\",\"code\":123456}"), id, code));
}

FC_TEST(input_body) {
    FcLinkInput in;
    FC_EXPECT(fc_link_parse_input(P("{\"kind\":\"key\",\"key\":\"left\",\"long\":false}"), 684, 1216, &in));
    FC_EXPECT_EQ_INT(in.kind, FcLinkInputKey);
    FC_EXPECT_EQ_INT(in.key, 1);
    FC_EXPECT(!in.long_press);
    FC_EXPECT(fc_link_parse_input(P("{\"kind\":\"key\",\"key\":\"right\",\"long\":true}"), 684, 1216, &in));
    FC_EXPECT_EQ_INT(in.key, 3);
    FC_EXPECT(in.long_press);
    FC_EXPECT(fc_link_parse_input(P("{\"kind\":\"key\",\"key\":\"middle\"}"), 684, 1216, &in));
    FC_EXPECT_EQ_INT(in.key, 2);
    FC_EXPECT(!fc_link_parse_input(P("{\"kind\":\"key\",\"key\":\"up\"}"), 684, 1216, &in));
    FC_EXPECT(!fc_link_parse_input(P("{\"kind\":\"key\",\"key\":\"left\",\"long\":1}"), 684, 1216, &in));
    FC_EXPECT(fc_link_parse_input(P("{\"kind\":\"tap\",\"x\":100,\"y\":200}"), 684, 1216, &in));
    FC_EXPECT_EQ_INT(in.kind, FcLinkInputTap);
    FC_EXPECT_EQ_INT(in.x, 100);
    FC_EXPECT_EQ_INT(in.y, 200);
    FC_EXPECT(fc_link_parse_input(P("{\"kind\":\"tap\",\"x\":683,\"y\":1215}"), 684, 1216, &in));
    FC_EXPECT(fc_link_parse_input(P("{\"kind\":\"tap\",\"x\":0,\"y\":0}"), 684, 1216, &in));
    FC_EXPECT(!fc_link_parse_input(P("{\"kind\":\"tap\",\"x\":684,\"y\":0}"), 684, 1216, &in));
    FC_EXPECT(!fc_link_parse_input(P("{\"kind\":\"tap\",\"x\":0,\"y\":1216}"), 684, 1216, &in));
    FC_EXPECT(!fc_link_parse_input(P("{\"kind\":\"tap\",\"x\":-1,\"y\":0}"), 684, 1216, &in));
    FC_EXPECT(!fc_link_parse_input(P("{\"kind\":\"tap\",\"x\":1.5,\"y\":0}"), 684, 1216, &in));
    FC_EXPECT(!fc_link_parse_input(P("{\"kind\":\"tap\",\"x\":\"1\",\"y\":0}"), 684, 1216, &in));
    FC_EXPECT(!fc_link_parse_input(P("{\"kind\":\"swipe\"}"), 684, 1216, &in));
}

#define SHA "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"

FC_TEST(ota_begin_body) {
    FcLinkOtaReq r;
    FC_EXPECT(fc_link_parse_ota_begin(P("{\"size\":2262768,\"sha256\":\"" SHA "\",\"version\":\"0.4.0\"}"), &r));
    FC_EXPECT_EQ_INT(r.size, 2262768);
    FC_EXPECT_EQ_INT(r.sha256[0], 0xe3);
    FC_EXPECT_EQ_INT(r.sha256[31], 0x55);
    FC_EXPECT(strcmp(r.version, "0.4.0") == 0);
    // Upper-case digest accepted; huge size saturates (the size check answers 413).
    FC_EXPECT(fc_link_parse_ota_begin(
        P("{\"size\":99999999999,\"sha256\":\"E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855\","
          "\"version\":\"1\"}"),
        &r));
    FC_EXPECT(r.size == UINT32_MAX);
    FC_EXPECT(!fc_link_parse_ota_begin(P("{\"size\":0,\"sha256\":\"" SHA "\",\"version\":\"1\"}"), &r));
    FC_EXPECT(!fc_link_parse_ota_begin(P("{\"size\":-5,\"sha256\":\"" SHA "\",\"version\":\"1\"}"), &r));
    FC_EXPECT(!fc_link_parse_ota_begin(P("{\"size\":1.5,\"sha256\":\"" SHA "\",\"version\":\"1\"}"), &r));
    FC_EXPECT(!fc_link_parse_ota_begin(P("{\"size\":\"5\",\"sha256\":\"" SHA "\",\"version\":\"1\"}"), &r));
    FC_EXPECT(!fc_link_parse_ota_begin(P("{\"size\":5,\"sha256\":\"e3b0\",\"version\":\"1\"}"), &r));
    FC_EXPECT(!fc_link_parse_ota_begin(P("{\"size\":5,\"sha256\":\"" SHA "0\",\"version\":\"1\"}"), &r));
    FC_EXPECT(!fc_link_parse_ota_begin(P("{\"size\":5,\"sha256\":\"" SHA "\",\"version\":\"\"}"), &r));
    FC_EXPECT(!fc_link_parse_ota_begin(P("{\"size\":5,\"sha256\":\"" SHA "\"}"), &r));
    FC_EXPECT(!fc_link_parse_ota_begin(
        P("{\"size\":5,\"sha256\":\"" SHA "\",\"version\":\"012345678901234567890123\"}"), &r));
    FC_EXPECT(fc_link_parse_ota_begin(P("{\"size\":5,\"sha256\":\"" SHA "\",\"version\":\"v\\u00e9\"}"), &r));
    FC_EXPECT(strcmp(r.version, "v?") == 0);
}

FC_TEST(body_size_limit) {
    char big[FC_LINK_BODY_MAX + 64];
    memset(big, ' ', sizeof(big));
    memcpy(big, "{\"host\":\"a\"}", 12);
    char host[33];
    FC_EXPECT(fc_link_parse_pair_request(big, FC_LINK_BODY_MAX, host));
    FC_EXPECT(!fc_link_parse_pair_request(big, FC_LINK_BODY_MAX + 1, host));
}

FC_TEST(ota_session_rules) {
    FcLinkOta o;
    memset(&o, 0, sizeof(o));
    FC_EXPECT(!fc_link_ota_match(&o, "0123456789abcdef", 0xFFu));
    o.state = FcLinkOtaOpen;
    strcpy(o.id, "0123456789abcdef");
    o.last_ms = 1000;
    FC_EXPECT(fc_link_ota_match(&o, "0123456789abcdef", 1u << FcLinkOtaOpen));
    FC_EXPECT(!fc_link_ota_match(&o, "0123456789abcdef", 1u << FcLinkOtaDone));
    FC_EXPECT(!fc_link_ota_match(&o, "0123456789abcdee", 1u << FcLinkOtaOpen));
    FC_EXPECT(!fc_link_ota_match(&o, "0123", 1u << FcLinkOtaOpen));
    FC_EXPECT(!fc_link_ota_idle(&o, 1000 + FC_LINK_OTA_IDLE_MS - 1));
    FC_EXPECT(fc_link_ota_idle(&o, 1000 + FC_LINK_OTA_IDLE_MS));
    o.state = FcLinkOtaWriting;
    FC_EXPECT(!fc_link_ota_idle(&o, 1000 + FC_LINK_OTA_IDLE_MS * 2));
    o.state = FcLinkOtaDone;
    FC_EXPECT(fc_link_ota_idle(&o, 1000 + FC_LINK_OTA_IDLE_MS));
}

FC_TEST(stage_sessions) {
    FcLinkStages t;
    memset(&t, 0, sizeof(t));
    const int a = fc_link_stage_put_begin(&t, "sketch", 1, 0);
    FC_REQUIRE(a >= 0);
    const int a2 = fc_link_stage_put_begin(&t, "sketch", 1, 10);  // parallel files of one app are fine
    FC_EXPECT_EQ_INT(a2, a);
    FC_EXPECT_EQ_INT(fc_link_stage_claim(&t, "sketch", 1), -1);  // writers running
    fc_link_stage_put_end(&t, a, 20);
    fc_link_stage_put_end(&t, a, 30);
    const int c = fc_link_stage_claim(&t, "sketch", 1);
    FC_EXPECT_EQ_INT(c, a);
    FC_EXPECT_EQ_INT(fc_link_stage_put_begin(&t, "sketch", 1, 40), -1);  // committing
    FC_EXPECT_EQ_INT(fc_link_stage_claim(&t, "sketch", 1), -1);
    fc_link_stage_drop(&t, c);
    FC_EXPECT(fc_link_stage_put_begin(&t, "sketch", 1, 50) >= 0);
    // No session yet (e.g. after a restart): claim makes one.
    const int d = fc_link_stage_claim(&t, "hello", 1);
    FC_EXPECT(d >= 0 && d != a);
    // A failed commit gives the claim back; the session stays and expires later.
    fc_link_stage_unclaim(&t, d, 100);
    FC_EXPECT(fc_link_stage_put_begin(&t, "hello", 1, 110) == d);
    fc_link_stage_put_end(&t, d, 120);
    char gone[65];
    FC_EXPECT(!fc_link_stage_take_expired(&t, 120 + FC_LINK_STAGE_IDLE_MS - 1, gone));
    FC_EXPECT_EQ_INT(fc_link_stage_claim(&t, "hello", 1), d);
    fc_link_stage_drop(&t, d);
    // Table full.
    FC_EXPECT(fc_link_stage_put_begin(&t, "b", 1, 0) >= 0);
    FC_EXPECT(fc_link_stage_put_begin(&t, "c", 1, 0) >= 0);
    FC_EXPECT(fc_link_stage_put_begin(&t, "d", 1, 0) >= 0);
    FC_EXPECT_EQ_INT(fc_link_stage_put_begin(&t, "e", 1, 0), -1);
    FC_EXPECT_EQ_INT(fc_link_stage_claim(&t, "e", 1), -1);
}

FC_TEST(stage_expiry) {
    FcLinkStages t;
    memset(&t, 0, sizeof(t));
    const int a = fc_link_stage_put_begin(&t, "sketch", 1, 1000);
    char dir[65];
    FC_EXPECT(!fc_link_stage_take_expired(&t, 1000 + FC_LINK_STAGE_IDLE_MS * 2, dir));  // writer active
    fc_link_stage_put_end(&t, a, 2000);
    FC_EXPECT(!fc_link_stage_take_expired(&t, 2000 + FC_LINK_STAGE_IDLE_MS - 1, dir));
    FC_EXPECT(fc_link_stage_take_expired(&t, 2000 + FC_LINK_STAGE_IDLE_MS, dir));
    FC_EXPECT(strcmp(dir, "sketch") == 0);
    FC_EXPECT(!fc_link_stage_take_expired(&t, 2000 + FC_LINK_STAGE_IDLE_MS, dir));
}

// 0.6.2: an uninstall claims a slot only as a guard; releasing it must free the
// slot (it used to be held for 10 min, so 4 uninstalls blocked every install).
FC_TEST(stage_release_after_uninstall) {
    FcLinkStages t;
    memset(&t, 0, sizeof(t));
    for (int round = 0; round < FC_LINK_STAGE_SLOTS + 2; round++) {
        const int s = fc_link_stage_claim(&t, "gone", 1);
        FC_EXPECT(s >= 0);
        fc_link_stage_release(&t, s, 100);
    }
    for (int k = 0; k < FC_LINK_STAGE_SLOTS; k++) {
        char dir[8];
        snprintf(dir, sizeof(dir), "d%d", k);
        FC_EXPECT(fc_link_stage_put_begin(&t, dir, 1, 200) >= 0);  // every slot still free
    }
    // A session with staged files survives an uninstall of the same dir.
    memset(&t, 0, sizeof(t));
    const int a = fc_link_stage_put_begin(&t, "sketch", 1, 0);
    fc_link_stage_put_end(&t, a, 10);
    const int c = fc_link_stage_claim(&t, "sketch", 1);
    FC_EXPECT_EQ_INT(c, a);
    fc_link_stage_release(&t, c, 20);
    FC_EXPECT(t.s[a].used && !t.s[a].committing);
    FC_EXPECT_EQ_INT(fc_link_stage_put_begin(&t, "sketch", 2, 30), -1);  // still owned by computer 1
}

FC_TEST(printable_copy) {
    char out[8];
    FC_EXPECT_EQ_INT(fc_link_printable(out, sizeof(out), "abc", 32), 3);
    FC_EXPECT(strcmp(out, "abc") == 0);
    FC_EXPECT_EQ_INT(fc_link_printable(out, sizeof(out), "abcdefghij", 32), 7);
    FC_EXPECT(strcmp(out, "abcdefg") == 0);
    FC_EXPECT_EQ_INT(fc_link_printable(out, sizeof(out), "abcdef", 2), 2);
    fc_link_printable(out, sizeof(out), "\x7F\xFF" "a", 32);
    FC_EXPECT(strcmp(out, "??a") == 0);
    fc_link_printable(out, sizeof(out), NULL, 32);
    FC_EXPECT(strcmp(out, "") == 0);
}

FC_TEST(stage_belongs_to_one_computer) {
    FcLinkStages t;
    memset(&t, 0, sizeof(t));
    const char* dir = "com.fangcun.sketch.with.a.long.id.012345678901234567890123456789";  // 64
    FC_REQUIRE(strlen(dir) == 64);
    const int a = fc_link_stage_put_begin(&t, dir, 0, 0);
    FC_REQUIRE(a >= 0);
    fc_link_stage_put_end(&t, a, 10);
    FC_EXPECT_EQ_INT(fc_link_stage_put_begin(&t, dir, 2, 20), -1);  // another computer: 409 busy
    FC_EXPECT_EQ_INT(fc_link_stage_claim(&t, dir, 2), -1);
    FC_EXPECT_EQ_INT(fc_link_stage_put_begin(&t, dir, 0, 30), a);   // the owner goes on
    fc_link_stage_put_end(&t, a, 40);
    FC_EXPECT_EQ_INT(fc_link_stage_claim(&t, dir, 0), a);
    fc_link_stage_drop(&t, a);
    FC_EXPECT(fc_link_stage_put_begin(&t, dir, 2, 50) >= 0);        // free again after the session
    char gone[65];
    FC_EXPECT(fc_link_stage_take_expired(&t, 50 + FC_LINK_STAGE_IDLE_MS * 2, gone) == false);  // writer active
    char too_long[70];
    memset(too_long, 'a', 65);
    too_long[65] = '\0';
    FC_EXPECT_EQ_INT(fc_link_stage_put_begin(&t, too_long, 0, 0), -1);
}

static const FcTestCase k_cases[] = {
    FC_CASE(pair_request_body), FC_CASE(pair_confirm_body), FC_CASE(input_body),
    FC_CASE(ota_begin_body),    FC_CASE(body_size_limit),   FC_CASE(ota_session_rules),
    FC_CASE(stage_sessions),    FC_CASE(stage_expiry),      FC_CASE(stage_release_after_uninstall),      FC_CASE(printable_copy),
    FC_CASE(stage_belongs_to_one_computer),
};
const FcTestSuite fc_link_suite_req = FC_SUITE("req", k_cases);
