/*
 * Host tests: names, routes, query values, Authorization (protocol §1, §3.6).
 */
#include <stdio.h>
#include <string.h>

#include "pos_link_names.h"
#include "pos_test.h"

POS_TEST(dir_names) {
    // The directory is the app id: [a-z0-9._-]{3,64}, no leading '.', no ".." (2026-12-20).
    POS_EXPECT(pos_link_dir_valid("sketch"));
    POS_EXPECT(pos_link_dir_valid("com.picoos.sketch"));
    POS_EXPECT(pos_link_dir_valid("a_b-9"));
    POS_EXPECT(pos_link_dir_valid("abc"));
    POS_EXPECT(pos_link_dir_valid("a.b"));
    POS_EXPECT(pos_link_dir_valid("app."));
    char d[70];
    memset(d, 'a', 64);
    d[64] = '\0';
    POS_EXPECT(pos_link_dir_valid(d));   // 64
    d[64] = 'a';
    d[65] = '\0';
    POS_EXPECT(!pos_link_dir_valid(d));  // 65
    POS_EXPECT(!pos_link_dir_valid("ab"));
    POS_EXPECT(!pos_link_dir_valid(""));
    POS_EXPECT(!pos_link_dir_valid(NULL));
    POS_EXPECT(!pos_link_dir_valid(".staging"));
    POS_EXPECT(!pos_link_dir_valid(".trash"));
    POS_EXPECT(!pos_link_dir_valid("com..sketch"));
    POS_EXPECT(!pos_link_dir_valid("..."));
    POS_EXPECT(!pos_link_dir_valid("Sketch"));  // upper case is not an id
    POS_EXPECT(!pos_link_dir_valid("a/b"));
    POS_EXPECT(!pos_link_dir_valid("a b"));
    POS_EXPECT(!pos_link_dir_valid("\xE7\x94\xBB"));
}

POS_TEST(file_paths) {
    POS_EXPECT(pos_link_path_valid("manifest.json"));
    POS_EXPECT(pos_link_path_valid("res/img/a.g4"));
    POS_EXPECT(pos_link_path_valid("a/b/c/d"));
    POS_EXPECT(pos_link_path_valid(".hidden"));
    POS_EXPECT(pos_link_path_valid("..."));
    POS_EXPECT(!pos_link_path_valid("a/b/c/d/e"));  // 5 segments
    POS_EXPECT(!pos_link_path_valid(".."));
    POS_EXPECT(!pos_link_path_valid("a/../b"));
    POS_EXPECT(!pos_link_path_valid("./a"));
    POS_EXPECT(!pos_link_path_valid("/a"));
    POS_EXPECT(!pos_link_path_valid("a/"));
    POS_EXPECT(!pos_link_path_valid("a//b"));
    POS_EXPECT(!pos_link_path_valid(""));
    POS_EXPECT(!pos_link_path_valid("a\\b"));
    POS_EXPECT(!pos_link_path_valid("a:b"));
    POS_EXPECT(!pos_link_path_valid("a%2e"));
    char seg[60];
    memset(seg, 'x', 48);
    seg[48] = '\0';
    POS_EXPECT(pos_link_path_valid(seg));
    seg[48] = 'x';
    seg[49] = '\0';
    POS_EXPECT(!pos_link_path_valid(seg));
}

POS_TEST(routes_simple) {
    PosLinkRoute r;
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/hello", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteHello);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/screen?after=3&wait=100", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteScreen);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/pair/request", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRoutePairRequest);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/pair/confirm", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRoutePairConfirm);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkDelete, "/api/v1/pair", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRoutePairDelete);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/logs/events?old=1", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteLogEvents);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/reboot", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteReboot);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/hello", &r), PosLinkRouteNotFound);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v2/hello", &r), PosLinkRouteNotFound);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/", &r), PosLinkRouteNotFound);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/info/x", &r), PosLinkRouteNotFound);
    POS_EXPECT(!pos_link_route_needs_auth(PosLinkRouteHello));
    POS_EXPECT(!pos_link_route_needs_auth(PosLinkRoutePairRequest));
    POS_EXPECT(!pos_link_route_needs_auth(PosLinkRoutePairConfirm));
    POS_EXPECT(pos_link_route_needs_auth(PosLinkRoutePairDelete));
    POS_EXPECT(pos_link_route_needs_auth(PosLinkRouteInfo));
    POS_EXPECT(pos_link_route_needs_auth(PosLinkRouteOtaBegin));
}

POS_TEST(routes_apps) {
    PosLinkRoute r;
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/apps", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteApps);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/apps/sketch/icon", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteAppIcon);
    POS_EXPECT(strcmp(r.dir, "sketch") == 0);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPut, "/api/v1/apps/sketch/stage/res/a.g4", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteAppStagePut);
    POS_EXPECT(strcmp(r.path, "res/a.g4") == 0);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/apps/sketch/commit", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteAppCommit);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkDelete, "/api/v1/apps/sketch/stage", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteAppStageDelete);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkDelete, "/api/v1/apps/sketch", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteAppDelete);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPut, "/api/v1/apps/com.picoos.sketch/stage/manifest.json", &r),
                      PosLinkRouteOk);
    POS_EXPECT(strcmp(r.dir, "com.picoos.sketch") == 0);
    POS_EXPECT(strcmp(r.path, "manifest.json") == 0);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/apps/com.picoos.sketch/icon", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/apps/com.picoos.sketch/commit", &r), PosLinkRouteOk);
    char uri[200];
    char d64[65];
    memset(d64, 'x', 64);
    d64[64] = '\0';
    snprintf(uri, sizeof(uri), "/api/v1/apps/%s/stage/a/b/c/d", d64);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPut, uri, &r), PosLinkRouteOk);
    POS_EXPECT(strcmp(r.dir, d64) == 0);
    snprintf(uri, sizeof(uri), "/api/v1/apps/%sx", d64);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkDelete, uri, &r), PosLinkRouteBadName);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkDelete, "/api/v1/apps/Sketch", &r), PosLinkRouteBadName);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkDelete, "/api/v1/apps/com..x", &r), PosLinkRouteBadName);
    // Paths that do not exist are 404 whatever their names look like.
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/nothing", &r), PosLinkRouteNotFound);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/apps/x/y/z", &r), PosLinkRouteNotFound);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkDelete, "/api/v1/apps/.staging", &r), PosLinkRouteBadName);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkDelete, "/api/v1/apps/..", &r), PosLinkRouteBadName);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPut, "/api/v1/apps/sketch/stage/../x", &r), PosLinkRouteBadName);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPut, "/api/v1/apps/sketch/stage/a/b/c/d/e", &r),
                      PosLinkRouteBadName);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPut, "/api/v1/apps/sketch/stage/", &r), PosLinkRouteBadName);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPut, "/api/v1/apps/sketch/stage", &r), PosLinkRouteNotFound);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/apps/sketch", &r), PosLinkRouteNotFound);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/apps/sketch/icon", &r), PosLinkRouteNotFound);
}

POS_TEST(routes_ota) {
    PosLinkRoute r;
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/ota/begin", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteOtaBegin);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPut, "/api/v1/ota/0123456789abcdef", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteOtaPut);
    POS_EXPECT(strcmp(r.ota_id, "0123456789abcdef") == 0);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/ota/0123456789abcdef/apply", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteOtaApply);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkDelete, "/api/v1/ota/0123456789abcdef", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteOtaDelete);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPut, "/api/v1/ota/0123456789ABCDEF", &r), PosLinkRouteBadName);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPut, "/api/v1/ota/0123", &r), PosLinkRouteBadName);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/ota/begin", &r), PosLinkRouteNotFound);
}

POS_TEST(query_values) {
    uint32_t v = 0;
    POS_EXPECT(pos_link_query_u32("/api/v1/screen?after=12&wait=500", "after", 0, &v));
    POS_EXPECT_EQ_INT(v, 12);
    POS_EXPECT(pos_link_query_u32("/api/v1/screen?after=12&wait=500", "wait", 0, &v));
    POS_EXPECT_EQ_INT(v, 500);
    POS_EXPECT(pos_link_query_u32("/api/v1/screen?after=12", "wait", 7, &v));
    POS_EXPECT_EQ_INT(v, 7);
    POS_EXPECT(pos_link_query_u32("/api/v1/screen", "after", 0, &v));
    POS_EXPECT_EQ_INT(v, 0);
    POS_EXPECT(pos_link_query_u32("/x?xafter=5&after=4294967295", "after", 0, &v));
    POS_EXPECT(v == 4294967295u);
    POS_EXPECT(!pos_link_query_u32("/x?after=4294967296", "after", 0, &v));
    POS_EXPECT(!pos_link_query_u32("/x?after=-1", "after", 0, &v));
    POS_EXPECT(!pos_link_query_u32("/x?after=", "after", 0, &v));
    POS_EXPECT(!pos_link_query_u32("/x?after=1a", "after", 0, &v));
}

POS_TEST(bearer_header) {
    uint8_t t[16];
    POS_EXPECT(pos_link_bearer_parse("Bearer 00112233445566778899aabbccddeeff", t));
    POS_EXPECT_EQ_INT(t[0], 0x00);
    POS_EXPECT_EQ_INT(t[15], 0xff);
    POS_EXPECT(pos_link_bearer_parse("  bearer   00112233445566778899aabbccddeeff  ", t));
    POS_EXPECT(!pos_link_bearer_parse("Bearer 00112233445566778899AABBCCDDEEFF", t));  // lower-case only
    POS_EXPECT(!pos_link_bearer_parse("Bearer 00112233445566778899aabbccddeef", t));
    POS_EXPECT(!pos_link_bearer_parse("Bearer 00112233445566778899aabbccddeeff0", t));
    POS_EXPECT(!pos_link_bearer_parse("Basic 00112233445566778899aabbccddeeff", t));
    POS_EXPECT(!pos_link_bearer_parse("Bearer00112233445566778899aabbccddeeff", t));
    POS_EXPECT(!pos_link_bearer_parse("", t));
    POS_EXPECT(!pos_link_bearer_parse(NULL, t));
}

POS_TEST(routes_app_control) {
    PosLinkRoute r;
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/apps/com.picoos.sketch/launch", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteAppLaunch);
    POS_EXPECT(strcmp(r.dir, "com.picoos.sketch") == 0);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/apps/com.picoos.sketch/enable", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteAppEnable);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/apps/stop", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteAppStop);
    POS_EXPECT(r.dir[0] == '\0');
    // "stop" is still an app name for the other routes.
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkDelete, "/api/v1/apps/stop", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteAppDelete);
    POS_EXPECT(strcmp(r.dir, "stop") == 0);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/apps/stop/launch", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteAppLaunch);
    // ?data=1 on DELETE: the route is the same, the query says what else to delete.
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkDelete, "/api/v1/apps/com.picoos.sketch?data=1", &r), PosLinkRouteOk);
    POS_EXPECT_EQ_INT(r.id, PosLinkRouteAppDelete);
    POS_EXPECT(strcmp(r.dir, "com.picoos.sketch") == 0);
    uint32_t v = 9;
    POS_EXPECT(pos_link_query_u32("/api/v1/apps/x?data=1", "data", 0, &v));
    POS_EXPECT_EQ_INT(v, 1);
    POS_EXPECT(pos_link_query_u32("/api/v1/apps/x", "data", 0, &v));
    POS_EXPECT_EQ_INT(v, 0);
    // Wrong methods and bad names
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/apps/x.y.z/launch", &r), PosLinkRouteNotFound);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkGet, "/api/v1/apps/stop", &r), PosLinkRouteNotFound);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPut, "/api/v1/apps/x.y.z/enable", &r), PosLinkRouteNotFound);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/apps/Bad/launch", &r), PosLinkRouteBadName);
    POS_EXPECT_EQ_INT(pos_link_route_parse(PosLinkPost, "/api/v1/apps/ab/enable", &r), PosLinkRouteBadName);
    POS_EXPECT(pos_link_route_needs_auth(PosLinkRouteAppLaunch));
    POS_EXPECT(pos_link_route_needs_auth(PosLinkRouteAppStop));
    POS_EXPECT(pos_link_route_needs_auth(PosLinkRouteAppEnable));
}

static const PosTestCase k_cases[] = {
    POS_CASE(dir_names),  POS_CASE(file_paths),   POS_CASE(routes_simple), POS_CASE(routes_apps),
    POS_CASE(routes_ota), POS_CASE(query_values), POS_CASE(bearer_header), POS_CASE(routes_app_control),
};
const PosTestSuite pos_link_suite_names = POS_SUITE("names", k_cases);
