/*
 * Host tests: names, routes, query values, Authorization (protocol §1, §3.6).
 */
#include <stdio.h>
#include <string.h>

#include "fc_link_names.h"
#include "fc_test.h"

FC_TEST(dir_names) {
    // The directory is the app id: [a-z0-9._-]{3,64}, no leading '.', no ".." (2026-12-20).
    FC_EXPECT(fc_link_dir_valid("sketch"));
    FC_EXPECT(fc_link_dir_valid("com.fangcun.sketch"));
    FC_EXPECT(fc_link_dir_valid("a_b-9"));
    FC_EXPECT(fc_link_dir_valid("abc"));
    FC_EXPECT(fc_link_dir_valid("a.b"));
    FC_EXPECT(fc_link_dir_valid("app."));
    char d[70];
    memset(d, 'a', 64);
    d[64] = '\0';
    FC_EXPECT(fc_link_dir_valid(d));   // 64
    d[64] = 'a';
    d[65] = '\0';
    FC_EXPECT(!fc_link_dir_valid(d));  // 65
    FC_EXPECT(!fc_link_dir_valid("ab"));
    FC_EXPECT(!fc_link_dir_valid(""));
    FC_EXPECT(!fc_link_dir_valid(NULL));
    FC_EXPECT(!fc_link_dir_valid(".staging"));
    FC_EXPECT(!fc_link_dir_valid(".trash"));
    FC_EXPECT(!fc_link_dir_valid("com..sketch"));
    FC_EXPECT(!fc_link_dir_valid("..."));
    FC_EXPECT(!fc_link_dir_valid("Sketch"));  // upper case is not an id
    FC_EXPECT(!fc_link_dir_valid("a/b"));
    FC_EXPECT(!fc_link_dir_valid("a b"));
    FC_EXPECT(!fc_link_dir_valid("\xE7\x94\xBB"));
}

FC_TEST(file_paths) {
    FC_EXPECT(fc_link_path_valid("manifest.json"));
    FC_EXPECT(fc_link_path_valid("res/img/a.g4"));
    FC_EXPECT(fc_link_path_valid("a/b/c/d"));
    FC_EXPECT(fc_link_path_valid(".hidden"));
    FC_EXPECT(fc_link_path_valid("..."));
    FC_EXPECT(!fc_link_path_valid("a/b/c/d/e"));  // 5 segments
    FC_EXPECT(!fc_link_path_valid(".."));
    FC_EXPECT(!fc_link_path_valid("a/../b"));
    FC_EXPECT(!fc_link_path_valid("./a"));
    FC_EXPECT(!fc_link_path_valid("/a"));
    FC_EXPECT(!fc_link_path_valid("a/"));
    FC_EXPECT(!fc_link_path_valid("a//b"));
    FC_EXPECT(!fc_link_path_valid(""));
    FC_EXPECT(!fc_link_path_valid("a\\b"));
    FC_EXPECT(!fc_link_path_valid("a:b"));
    FC_EXPECT(!fc_link_path_valid("a%2e"));
    char seg[60];
    memset(seg, 'x', 48);
    seg[48] = '\0';
    FC_EXPECT(fc_link_path_valid(seg));
    seg[48] = 'x';
    seg[49] = '\0';
    FC_EXPECT(!fc_link_path_valid(seg));
}

FC_TEST(routes_simple) {
    FcLinkRoute r;
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/hello", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteHello);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/screen?after=3&wait=100", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteScreen);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/pair/request", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRoutePairRequest);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/pair/confirm", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRoutePairConfirm);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkDelete, "/api/v1/pair", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRoutePairDelete);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/logs/events?old=1", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteLogEvents);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/reboot", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteReboot);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/hello", &r), FcLinkRouteNotFound);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v2/hello", &r), FcLinkRouteNotFound);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/", &r), FcLinkRouteNotFound);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/info/x", &r), FcLinkRouteNotFound);
    FC_EXPECT(!fc_link_route_needs_auth(FcLinkRouteHello));
    FC_EXPECT(!fc_link_route_needs_auth(FcLinkRoutePairRequest));
    FC_EXPECT(!fc_link_route_needs_auth(FcLinkRoutePairConfirm));
    FC_EXPECT(fc_link_route_needs_auth(FcLinkRoutePairDelete));
    FC_EXPECT(fc_link_route_needs_auth(FcLinkRouteInfo));
    FC_EXPECT(fc_link_route_needs_auth(FcLinkRouteOtaBegin));
}

FC_TEST(routes_apps) {
    FcLinkRoute r;
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/apps", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteApps);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/apps/sketch/icon", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteAppIcon);
    FC_EXPECT(strcmp(r.dir, "sketch") == 0);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPut, "/api/v1/apps/sketch/stage/res/a.g4", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteAppStagePut);
    FC_EXPECT(strcmp(r.path, "res/a.g4") == 0);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/apps/sketch/commit", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteAppCommit);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkDelete, "/api/v1/apps/sketch/stage", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteAppStageDelete);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkDelete, "/api/v1/apps/sketch", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteAppDelete);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPut, "/api/v1/apps/com.fangcun.sketch/stage/manifest.json", &r),
                      FcLinkRouteOk);
    FC_EXPECT(strcmp(r.dir, "com.fangcun.sketch") == 0);
    FC_EXPECT(strcmp(r.path, "manifest.json") == 0);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/apps/com.fangcun.sketch/icon", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/apps/com.fangcun.sketch/commit", &r), FcLinkRouteOk);
    char uri[200];
    char d64[65];
    memset(d64, 'x', 64);
    d64[64] = '\0';
    snprintf(uri, sizeof(uri), "/api/v1/apps/%s/stage/a/b/c/d", d64);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPut, uri, &r), FcLinkRouteOk);
    FC_EXPECT(strcmp(r.dir, d64) == 0);
    snprintf(uri, sizeof(uri), "/api/v1/apps/%sx", d64);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkDelete, uri, &r), FcLinkRouteBadName);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkDelete, "/api/v1/apps/Sketch", &r), FcLinkRouteBadName);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkDelete, "/api/v1/apps/com..x", &r), FcLinkRouteBadName);
    // Paths that do not exist are 404 whatever their names look like.
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/nothing", &r), FcLinkRouteNotFound);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/apps/x/y/z", &r), FcLinkRouteNotFound);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkDelete, "/api/v1/apps/.staging", &r), FcLinkRouteBadName);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkDelete, "/api/v1/apps/..", &r), FcLinkRouteBadName);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPut, "/api/v1/apps/sketch/stage/../x", &r), FcLinkRouteBadName);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPut, "/api/v1/apps/sketch/stage/a/b/c/d/e", &r),
                      FcLinkRouteBadName);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPut, "/api/v1/apps/sketch/stage/", &r), FcLinkRouteBadName);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPut, "/api/v1/apps/sketch/stage", &r), FcLinkRouteNotFound);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/apps/sketch", &r), FcLinkRouteNotFound);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/apps/sketch/icon", &r), FcLinkRouteNotFound);
}

FC_TEST(routes_ota) {
    FcLinkRoute r;
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/ota/begin", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteOtaBegin);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPut, "/api/v1/ota/0123456789abcdef", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteOtaPut);
    FC_EXPECT(strcmp(r.ota_id, "0123456789abcdef") == 0);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/ota/0123456789abcdef/apply", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteOtaApply);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkDelete, "/api/v1/ota/0123456789abcdef", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteOtaDelete);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPut, "/api/v1/ota/0123456789ABCDEF", &r), FcLinkRouteBadName);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPut, "/api/v1/ota/0123", &r), FcLinkRouteBadName);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/ota/begin", &r), FcLinkRouteNotFound);
}

FC_TEST(query_values) {
    uint32_t v = 0;
    FC_EXPECT(fc_link_query_u32("/api/v1/screen?after=12&wait=500", "after", 0, &v));
    FC_EXPECT_EQ_INT(v, 12);
    FC_EXPECT(fc_link_query_u32("/api/v1/screen?after=12&wait=500", "wait", 0, &v));
    FC_EXPECT_EQ_INT(v, 500);
    FC_EXPECT(fc_link_query_u32("/api/v1/screen?after=12", "wait", 7, &v));
    FC_EXPECT_EQ_INT(v, 7);
    FC_EXPECT(fc_link_query_u32("/api/v1/screen", "after", 0, &v));
    FC_EXPECT_EQ_INT(v, 0);
    FC_EXPECT(fc_link_query_u32("/x?xafter=5&after=4294967295", "after", 0, &v));
    FC_EXPECT(v == 4294967295u);
    FC_EXPECT(!fc_link_query_u32("/x?after=4294967296", "after", 0, &v));
    FC_EXPECT(!fc_link_query_u32("/x?after=-1", "after", 0, &v));
    FC_EXPECT(!fc_link_query_u32("/x?after=", "after", 0, &v));
    FC_EXPECT(!fc_link_query_u32("/x?after=1a", "after", 0, &v));
}

FC_TEST(bearer_header) {
    uint8_t t[16];
    FC_EXPECT(fc_link_bearer_parse("Bearer 00112233445566778899aabbccddeeff", t));
    FC_EXPECT_EQ_INT(t[0], 0x00);
    FC_EXPECT_EQ_INT(t[15], 0xff);
    FC_EXPECT(fc_link_bearer_parse("  bearer   00112233445566778899aabbccddeeff  ", t));
    FC_EXPECT(!fc_link_bearer_parse("Bearer 00112233445566778899AABBCCDDEEFF", t));  // lower-case only
    FC_EXPECT(!fc_link_bearer_parse("Bearer 00112233445566778899aabbccddeef", t));
    FC_EXPECT(!fc_link_bearer_parse("Bearer 00112233445566778899aabbccddeeff0", t));
    FC_EXPECT(!fc_link_bearer_parse("Basic 00112233445566778899aabbccddeeff", t));
    FC_EXPECT(!fc_link_bearer_parse("Bearer00112233445566778899aabbccddeeff", t));
    FC_EXPECT(!fc_link_bearer_parse("", t));
    FC_EXPECT(!fc_link_bearer_parse(NULL, t));
}

FC_TEST(routes_app_control) {
    FcLinkRoute r;
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/apps/com.fangcun.sketch/launch", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteAppLaunch);
    FC_EXPECT(strcmp(r.dir, "com.fangcun.sketch") == 0);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/apps/com.fangcun.sketch/enable", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteAppEnable);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/apps/stop", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteAppStop);
    FC_EXPECT(r.dir[0] == '\0');
    // "stop" is still an app name for the other routes.
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkDelete, "/api/v1/apps/stop", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteAppDelete);
    FC_EXPECT(strcmp(r.dir, "stop") == 0);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/apps/stop/launch", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteAppLaunch);
    // ?data=1 on DELETE: the route is the same, the query says what else to delete.
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkDelete, "/api/v1/apps/com.fangcun.sketch?data=1", &r), FcLinkRouteOk);
    FC_EXPECT_EQ_INT(r.id, FcLinkRouteAppDelete);
    FC_EXPECT(strcmp(r.dir, "com.fangcun.sketch") == 0);
    uint32_t v = 9;
    FC_EXPECT(fc_link_query_u32("/api/v1/apps/x?data=1", "data", 0, &v));
    FC_EXPECT_EQ_INT(v, 1);
    FC_EXPECT(fc_link_query_u32("/api/v1/apps/x", "data", 0, &v));
    FC_EXPECT_EQ_INT(v, 0);
    // Wrong methods and bad names
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/apps/x.y.z/launch", &r), FcLinkRouteNotFound);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkGet, "/api/v1/apps/stop", &r), FcLinkRouteNotFound);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPut, "/api/v1/apps/x.y.z/enable", &r), FcLinkRouteNotFound);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/apps/Bad/launch", &r), FcLinkRouteBadName);
    FC_EXPECT_EQ_INT(fc_link_route_parse(FcLinkPost, "/api/v1/apps/ab/enable", &r), FcLinkRouteBadName);
    FC_EXPECT(fc_link_route_needs_auth(FcLinkRouteAppLaunch));
    FC_EXPECT(fc_link_route_needs_auth(FcLinkRouteAppStop));
    FC_EXPECT(fc_link_route_needs_auth(FcLinkRouteAppEnable));
}

FC_TEST(discovery_probe) {
    FC_EXPECT_EQ_INT(FC_LINK_PROBE_LEN, 7);
    FC_EXPECT(fc_link_is_probe("FCLINK?", 7));
    char with_nul[8] = "FCLINK?";
    FC_EXPECT(!fc_link_is_probe(with_nul, 8));          // trailing NUL: wrong length
    FC_EXPECT(!fc_link_is_probe("FCLINK?", 6));
    FC_EXPECT(!fc_link_is_probe("FCLINK", 6));
    FC_EXPECT(!fc_link_is_probe("PICOLINK?", 9));       // the old PicoLink probe
    FC_EXPECT(!fc_link_is_probe("PICOLINK?", 7));
    FC_EXPECT(!fc_link_is_probe("fclink?", 7));         // case matters
    FC_EXPECT(!fc_link_is_probe("FCLINK!", 7));
    FC_EXPECT(!fc_link_is_probe(NULL, 7));
    FC_EXPECT(!fc_link_is_probe("FCLINK?", 0));
    FC_EXPECT(!fc_link_is_probe("FCLINK?", -1));
}

static const FcTestCase k_cases[] = {
    FC_CASE(dir_names),  FC_CASE(file_paths),   FC_CASE(routes_simple), FC_CASE(routes_apps),
    FC_CASE(routes_ota), FC_CASE(query_values), FC_CASE(bearer_header), FC_CASE(routes_app_control),
    FC_CASE(discovery_probe),
};
const FcTestSuite fc_link_suite_names = FC_SUITE("names", k_cases);
