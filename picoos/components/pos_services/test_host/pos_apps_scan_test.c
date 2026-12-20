/*
 * Host tests for logic/pos_apps_scan.c (M2 spec §6.4), including a whole scan of a
 * temporary directory tree.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define make_dir(p) _mkdir(p)
#define get_pid() _getpid()
#else
#include <unistd.h>
#define make_dir(p) mkdir((p), 0775)
#define get_pid() getpid()
#endif

#include "pos_apps_scan.h"
#include "pos_test.h"

// Fake font: has every glyph except U+9F98 (龘) and U+2603 (☃).
static bool fake_has_glyphs(const char* s) { return strstr(s, "龘") == NULL && strstr(s, "☃") == NULL; }

static const PosAppsEnv k_env = { 0, 1, fake_has_glyphs };

#define GOOD                                                                                              \
    "{\"manifest\":1,\"id\":\"com.picoos.hello\",\"name\":{\"zh\":\"你好\",\"en\":\"Hello\"},\"version\":" \
    "\"1.0.0\",\"target\":\"read_pico\",\"api\":\"0.1\""

static PosAppRecord check(const char* json, const char* dir) {
    PosAppRecord r;
    pos_apps_check_manifest(json, strlen(json), dir, &k_env, &r);
    return r;
}

static bool reason_is(const PosAppRecord* r, const char* want) { return !r->runnable && strcmp(r->reason, want) == 0; }

POS_TEST(api_parse) {
    int a = -1, b = -1;
    POS_EXPECT(pos_apps_parse_api("0.1", &a, &b) && a == 0 && b == 1);
    POS_EXPECT(pos_apps_parse_api("12.345", &a, &b) && a == 12 && b == 345);
    POS_EXPECT(!pos_apps_parse_api("1", &a, &b));
    POS_EXPECT(!pos_apps_parse_api("1.", &a, &b));
    POS_EXPECT(!pos_apps_parse_api(".1", &a, &b));
    POS_EXPECT(!pos_apps_parse_api("1.2.3", &a, &b));
    POS_EXPECT(!pos_apps_parse_api("v1.0", &a, &b));
    POS_EXPECT(!pos_apps_parse_api("", &a, &b));
    POS_EXPECT(!pos_apps_parse_api(NULL, &a, &b));
    POS_EXPECT(!pos_apps_parse_api("99999.1", &a, &b));
}

POS_TEST(id_rules) {
    POS_EXPECT(pos_apps_id_valid("abc"));
    POS_EXPECT(pos_apps_id_valid("com.picoos.test_1-a"));
    POS_EXPECT(!pos_apps_id_valid("ab"));
    POS_EXPECT(!pos_apps_id_valid("Com.x.y"));
    POS_EXPECT(!pos_apps_id_valid("a/b.c"));
    POS_EXPECT(!pos_apps_id_valid("a b.c"));
    char id65[66];
    memset(id65, 'a', 65);
    id65[65] = '\0';
    POS_EXPECT(!pos_apps_id_valid(id65));
    id65[64] = '\0';
    POS_EXPECT(pos_apps_id_valid(id65));
}

POS_TEST(manifest_good_with_defaults) {
    PosAppRecord r = check(GOOD "}", "com.picoos.hello");
    POS_EXPECT(r.runnable);
    POS_EXPECT(strcmp(r.reason, "") == 0);
    POS_EXPECT(strcmp(r.id, "com.picoos.hello") == 0);
    POS_EXPECT(strcmp(r.name, "你好") == 0);
    POS_EXPECT(strcmp(r.version, "1.0.0") == 0);
    POS_EXPECT(strcmp(r.entry, "app.elf") == 0);
    POS_EXPECT_EQ_INT(r.stack_kb, 8);
    POS_EXPECT_EQ_INT(r.heap_kb, 512);
    POS_EXPECT(!r.has_elf_size && !r.has_elf_crc32);
}

POS_TEST(manifest_optional_fields) {
    PosAppRecord r = check(GOOD ",\"entry\":\"main.elf\",\"stack_kb\":32,\"heap_kb\":16,\"elf_size\":2448,"
                                "\"elf_crc32\":\"89ABCDEF\",\"permissions\":[\"x\"],\"author\":\"me\"}",
                           "com.picoos.hello");
    POS_EXPECT(r.runnable);
    POS_EXPECT(strcmp(r.entry, "main.elf") == 0);
    POS_EXPECT_EQ_INT(r.stack_kb, 32);
    POS_EXPECT_EQ_INT(r.heap_kb, 16);
    POS_EXPECT(r.has_elf_size && r.elf_size == 2448u);
    POS_EXPECT(r.has_elf_crc32 && r.elf_crc32 == 0x89ABCDEFu);
    r = check(GOOD ",\"elf_crc32\":305419896}", "com.picoos.hello");
    POS_EXPECT(r.runnable && r.elf_crc32 == 0x12345678u);
}

POS_TEST(manifest_reasons) {
    PosAppRecord r = check("{not json", "x.y.z");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    POS_EXPECT(strcmp(r.name, "x.y.z") == 0);
    r = check("[1,2]", "x.y.z");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    r = check("{\"manifest\":2,\"id\":\"com.picoos.hello\",\"name\":\"A\",\"version\":\"1\",\"target\":\"read_pico\","
              "\"api\":\"0.1\"}",
              "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_MANIFEST_VERSION));
    POS_EXPECT(strcmp(r.name, "A") == 0);  // the name is still shown
    r = check(GOOD "}", "com.picoos.other");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_ID_MISMATCH));
    POS_EXPECT(strcmp(r.id, "com.picoos.other") == 0);
    r = check("{\"manifest\":1,\"id\":\"com.picoos.hello\",\"name\":5,\"version\":\"1\",\"target\":\"read_pico\","
              "\"api\":\"0.1\"}",
              "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    r = check("{\"manifest\":1,\"id\":\"com.picoos.hello\",\"name\":\"A\",\"version\":\"123456789012345678901234\","
              "\"target\":\"read_pico\",\"api\":\"0.1\"}",
              "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    r = check("{\"manifest\":1,\"id\":\"com.picoos.hello\",\"name\":\"A\",\"version\":\"1\",\"target\":\"other\","
              "\"api\":\"0.1\"}",
              "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_TARGET));
    r = check(GOOD ",\"entry\":\"../x.elf\"}", "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    r = check(GOOD ",\"entry\":\"a/b\"}", "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    r = check(GOOD ",\"entry\":\"a\\\\b\"}", "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    r = check(GOOD ",\"stack_kb\":3}", "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    r = check(GOOD ",\"stack_kb\":33}", "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    r = check(GOOD ",\"heap_kb\":3073}", "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    r = check(GOOD ",\"heap_kb\":\"512\"}", "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    r = check(GOOD ",\"elf_crc32\":\"xyz\"}", "com.picoos.hello");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
}

POS_TEST(manifest_api_versions) {
    const char* fmt = "{\"manifest\":1,\"id\":\"a.b.c\",\"name\":\"A\",\"version\":\"1\",\"target\":\"read_pico\","
                      "\"api\":\"%s\"}";
    char json[256];
    PosAppRecord r;
    snprintf(json, sizeof(json), fmt, "0.0");
    r = check(json, "a.b.c");
    POS_EXPECT(r.runnable);
    snprintf(json, sizeof(json), fmt, "0.1");
    r = check(json, "a.b.c");
    POS_EXPECT(r.runnable);
    snprintf(json, sizeof(json), fmt, "0.2");
    r = check(json, "a.b.c");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_NEED_SYSTEM));
    snprintf(json, sizeof(json), fmt, "1.0");
    r = check(json, "a.b.c");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_NEED_SYSTEM));
    const PosAppsEnv env2 = { 2, 0, NULL };
    snprintf(json, sizeof(json), fmt, "1.9");
    pos_apps_check_manifest(json, strlen(json), "a.b.c", &env2, &r);
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_APP_TOO_OLD));
    snprintf(json, sizeof(json), fmt, "0.x");
    r = check(json, "a.b.c");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    // M2.3: a 0.2 system runs 0.1 and 0.2 apps; 0.3 asks for a newer system.
    const PosAppsEnv env02 = { 0, 2, NULL };
    snprintf(json, sizeof(json), fmt, "0.1");
    pos_apps_check_manifest(json, strlen(json), "a.b.c", &env02, &r);
    POS_EXPECT(r.runnable);
    snprintf(json, sizeof(json), fmt, "0.2");
    pos_apps_check_manifest(json, strlen(json), "a.b.c", &env02, &r);
    POS_EXPECT(r.runnable);
    snprintf(json, sizeof(json), fmt, "0.3");
    pos_apps_check_manifest(json, strlen(json), "a.b.c", &env02, &r);
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_NEED_SYSTEM));
}

POS_TEST(display_name_choice) {
    const char* fmt = "{\"manifest\":1,\"id\":\"a.b.c\",\"name\":%s,\"version\":\"1\",\"target\":\"read_pico\","
                      "\"api\":\"0.1\"}";
    char json[256];
    PosAppRecord r;
    snprintf(json, sizeof(json), fmt, "{\"zh\":\"龘龘\",\"en\":\"Dragon\"}");
    r = check(json, "a.b.c");
    POS_EXPECT(r.runnable && strcmp(r.name, "Dragon") == 0);
    snprintf(json, sizeof(json), fmt, "{\"zh\":\"龘\"}");
    r = check(json, "a.b.c");
    POS_EXPECT(r.runnable && strcmp(r.name, "a.b.c") == 0);
    snprintf(json, sizeof(json), fmt, "{\"en\":\"Only\"}");
    r = check(json, "a.b.c");
    POS_EXPECT(r.runnable && strcmp(r.name, "Only") == 0);
    snprintf(json, sizeof(json), fmt, "\"雪人☃\"");
    r = check(json, "a.b.c");
    POS_EXPECT(r.runnable && strcmp(r.name, "a.b.c") == 0);
    snprintf(json, sizeof(json), fmt, "{}");
    r = check(json, "a.b.c");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
    snprintf(json, sizeof(json), fmt, "{\"zh\":1}");
    r = check(json, "a.b.c");
    POS_EXPECT(reason_is(&r, POS_APPS_REASON_BROKEN));
}

POS_TEST(sort_by_name_then_id) {
    PosAppRecord r[4];
    memset(r, 0, sizeof(r));
    strcpy(r[0].name, "画板");
    strcpy(r[0].id, "b");
    strcpy(r[1].name, "Zed");
    strcpy(r[1].id, "z");
    strcpy(r[2].name, "Same");
    strcpy(r[2].id, "y");
    strcpy(r[3].name, "Same");
    strcpy(r[3].id, "x");
    pos_apps_sort(r, 4);
    POS_EXPECT(strcmp(r[0].id, "x") == 0);
    POS_EXPECT(strcmp(r[1].id, "y") == 0);
    POS_EXPECT(strcmp(r[2].id, "z") == 0);
    POS_EXPECT(strcmp(r[3].id, "b") == 0);  // UTF-8 lead bytes sort after ASCII
}

/* ---- Whole scan in a temporary directory ---- */

static char g_root[256];

static void path_join(char* out, size_t n, const char* a, const char* b) { snprintf(out, n, "%s/%s", a, b); }

static void write_file(const char* dir, const char* name, const void* data, size_t len) {
    char p[400];
    path_join(p, sizeof(p), dir, name);
    FILE* f = fopen(p, "wb");
    if (f == NULL) return;
    fwrite(data, 1, len, f);
    fclose(f);
}

static void make_app(const char* apps, const char* dir, const char* manifest, bool elf, size_t icon_bytes) {
    char d[400];
    path_join(d, sizeof(d), apps, dir);
    make_dir(d);
    if (manifest != NULL) write_file(d, "manifest.json", manifest, strlen(manifest));
    if (elf) write_file(d, "app.elf", "\x7f" "ELF", 4);
    if (icon_bytes > 0) {
        char* icon = calloc(1, icon_bytes);
        write_file(d, "icon.g4", icon, icon_bytes);
        free(icon);
    }
}

static const char* manifest_for(const char* id, const char* name, char* buf, size_t n) {
    snprintf(buf, n,
             "{\"manifest\":1,\"id\":\"%s\",\"name\":\"%s\",\"version\":\"1.0\",\"target\":\"read_pico\","
             "\"api\":\"0.1\"}",
             id, name);
    return buf;
}

static const char* make_tree(void) {
    const char* tmp = getenv("TEMP");
    if (tmp == NULL) tmp = getenv("TMPDIR");
    if (tmp == NULL) tmp = "/tmp";
    snprintf(g_root, sizeof(g_root), "%s/pos_apps_scan_%d", tmp, (int)get_pid());
    make_dir(g_root);
    static char apps[300];
    path_join(apps, sizeof(apps), g_root, "apps");
    make_dir(apps);
    char m[512];
    make_app(apps, "com.picoos.hello", manifest_for("com.picoos.hello", "你好", m, sizeof(m)), true, 4608);
    make_app(apps, "com.picoos.sketch", manifest_for("com.picoos.sketch", "画板", m, sizeof(m)), true, 100);
    make_app(apps, "com.picoos.noelf", manifest_for("com.picoos.noelf", "Aaa", m, sizeof(m)), false, 0);
    make_app(apps, "no_manifest_here", NULL, true, 0);
    make_app(apps, "com.picoos.badjson", "{oops", true, 0);
    make_app(apps, "com.picoos.wrongdir", manifest_for("com.picoos.right", "Bbb", m, sizeof(m)), true, 0);
    make_app(apps, ".hidden", manifest_for(".hidden", "H", m, sizeof(m)), true, 0);
    write_file(apps, "stray.txt", "x", 1);
    return apps;
}

static const PosAppRecord* find(const PosAppRecord* r, int n, const char* dir) {
    for (int i = 0; i < n; i++) {
        if (strcmp(r[i].dir, dir) == 0) return &r[i];
    }
    return NULL;
}

POS_TEST(scan_directory_tree) {
    const char* apps = make_tree();
    PosAppRecord recs[POS_APPS_MAX];
    int skipped = -1;
    const int n = pos_apps_scan_dir(apps, &k_env, recs, POS_APPS_MAX, &skipped);
    POS_REQUIRE(n == 6);
    POS_EXPECT_EQ_INT(skipped, 0);
    // Sorted by display name: "Aaa", "Bbb", "com.picoos.badjson", "no_manifest_here", "你好", "画板".
    POS_EXPECT(strcmp(recs[0].name, "Aaa") == 0);
    POS_EXPECT(strcmp(recs[1].name, "Bbb") == 0);
    POS_EXPECT(strcmp(recs[4].name, "你好") == 0);
    POS_EXPECT(strcmp(recs[5].name, "画板") == 0);

    const PosAppRecord* r = find(recs, n, "com.picoos.hello");
    POS_REQUIRE(r != NULL);
    POS_EXPECT(r->runnable && r->has_icon);
    r = find(recs, n, "com.picoos.sketch");
    POS_REQUIRE(r != NULL);
    POS_EXPECT(r->runnable && !r->has_icon);  // icon of the wrong size
    r = find(recs, n, "com.picoos.noelf");
    POS_REQUIRE(r != NULL);
    POS_EXPECT(reason_is(r, POS_APPS_REASON_NO_ELF));
    r = find(recs, n, "no_manifest_here");
    POS_REQUIRE(r != NULL);
    POS_EXPECT(reason_is(r, POS_APPS_REASON_NO_MANIFEST));
    POS_EXPECT(strcmp(r->name, "no_manifest_here") == 0);
    r = find(recs, n, "com.picoos.badjson");
    POS_REQUIRE(r != NULL);
    POS_EXPECT(reason_is(r, POS_APPS_REASON_BROKEN));
    r = find(recs, n, "com.picoos.wrongdir");
    POS_REQUIRE(r != NULL);
    POS_EXPECT(reason_is(r, POS_APPS_REASON_ID_MISMATCH));

    // M4: which records count as a bad manifest (PicoLink's commit refuses them).
    POS_EXPECT(find(recs, n, "com.picoos.wrongdir")->manifest_bad);
    POS_EXPECT(find(recs, n, "com.picoos.badjson")->manifest_bad);
    POS_EXPECT(find(recs, n, "no_manifest_here")->manifest_bad);
    POS_EXPECT(!find(recs, n, "com.picoos.noelf")->manifest_bad);   // valid, only not runnable
    POS_EXPECT(!find(recs, n, "com.picoos.hello")->manifest_bad);
    PosAppRecord one;
    pos_apps_scan_one(apps, "com.picoos.hello", &k_env, &one);
    POS_EXPECT(one.runnable && one.has_icon && !one.manifest_bad);
    pos_apps_scan_one(apps, "not.there", &k_env, &one);
    POS_EXPECT(!one.runnable && one.manifest_bad && reason_is(&one, POS_APPS_REASON_NO_MANIFEST));

    // Limit: only 4 records, 2 counted as skipped.
    const int m = pos_apps_scan_dir(apps, &k_env, recs, 4, &skipped);
    POS_EXPECT_EQ_INT(m, 4);
    POS_EXPECT_EQ_INT(skipped, 2);

    char missing[300];
    path_join(missing, sizeof(missing), g_root, "nope");
    POS_EXPECT_EQ_INT(pos_apps_scan_dir(missing, &k_env, recs, POS_APPS_MAX, &skipped), -1);
}

POS_TEST(manifest_bad_only_for_the_manifest_itself) {
    PosAppRecord r = check(GOOD "}", "com.picoos.hello");
    POS_EXPECT(r.runnable && !r.manifest_bad);
    r = check("{\"manifest\":1,\"id\":\"com.picoos.hello\",\"name\":\"H\",\"version\":\"1.0\","
              "\"target\":\"other\",\"api\":\"0.1\"}", "com.picoos.hello");
    POS_EXPECT(!r.runnable && !r.manifest_bad && reason_is(&r, POS_APPS_REASON_TARGET));
    r = check("{\"manifest\":1,\"id\":\"com.picoos.hello\",\"name\":\"H\",\"version\":\"1.0\","
              "\"target\":\"read_pico\",\"api\":\"9.0\"}", "com.picoos.hello");
    POS_EXPECT(!r.runnable && !r.manifest_bad && reason_is(&r, POS_APPS_REASON_NEED_SYSTEM));
    // Target first (its reason is kept), then a broken field: still a bad manifest.
    r = check("{\"manifest\":1,\"id\":\"com.picoos.hello\",\"name\":\"H\",\"version\":\"1.0\","
              "\"target\":\"other\",\"api\":\"x\"}", "com.picoos.hello");
    POS_EXPECT(!r.runnable && r.manifest_bad && reason_is(&r, POS_APPS_REASON_TARGET));
    r = check("{\"manifest\":2}", "com.picoos.hello");
    POS_EXPECT(r.manifest_bad);
}

POS_TEST(icon_declaration_parsed) {
    PosAppRecord r = check(GOOD ",\"icon\":{\"file\":\"icon.g4\",\"size\":96,\"crc32\":\"0A1B2C3D\"}}", "com.picoos.hello");
    POS_EXPECT(r.runnable && r.icon_declared && r.icon_meta_ok && r.icon_crc32 == 0x0A1B2C3Du);
    // A bad declaration costs only the icon, never the app.
    r = check(GOOD ",\"icon\":{\"file\":\"icon.png\",\"size\":96,\"crc32\":\"0A1B2C3D\"}}", "com.picoos.hello");
    POS_EXPECT(r.runnable && r.icon_declared && !r.icon_meta_ok);
    r = check(GOOD ",\"icon\":{\"file\":\"icon.g4\",\"size\":48,\"crc32\":\"0A1B2C3D\"}}", "com.picoos.hello");
    POS_EXPECT(r.runnable && r.icon_declared && !r.icon_meta_ok);
    r = check(GOOD ",\"icon\":{\"file\":\"icon.g4\",\"size\":96}}", "com.picoos.hello");
    POS_EXPECT(r.runnable && r.icon_declared && !r.icon_meta_ok);
    r = check(GOOD ",\"icon\":{\"file\":\"icon.g4\",\"size\":96,\"crc32\":\"xyz\"}}", "com.picoos.hello");
    POS_EXPECT(r.runnable && r.icon_declared && !r.icon_meta_ok);
    r = check(GOOD ",\"icon\":\"icon.g4\"}", "com.picoos.hello");
    POS_EXPECT(r.runnable && r.icon_declared && !r.icon_meta_ok);
    r = check(GOOD "}", "com.picoos.hello");
    POS_EXPECT(r.runnable && !r.icon_declared && !r.icon_meta_ok);
}

POS_TEST(icon_rule_declared_and_old_packages) {
    PosAppRecord r = check(GOOD ",\"icon\":{\"file\":\"icon.g4\",\"size\":96,\"crc32\":\"1\"}}", "com.picoos.hello");
    pos_apps_resolve_icon(&r, 4608);
    POS_EXPECT(r.has_icon && r.icon_check_crc);
    pos_apps_resolve_icon(&r, 4607);
    POS_EXPECT(!r.has_icon && !r.icon_check_crc);
    pos_apps_resolve_icon(&r, -1);
    POS_EXPECT(!r.has_icon);
    // Declared but invalid declaration: no icon even with the right file.
    r = check(GOOD ",\"icon\":{\"file\":\"icon.g4\",\"size\":48,\"crc32\":\"1\"}}", "com.picoos.hello");
    pos_apps_resolve_icon(&r, 4608);
    POS_EXPECT(!r.has_icon);
    // M2 package: no declaration, a 4608-byte icon.g4 is used without a CRC check.
    r = check(GOOD "}", "com.picoos.hello");
    pos_apps_resolve_icon(&r, 4608);
    POS_EXPECT(r.has_icon && !r.icon_check_crc);
    pos_apps_resolve_icon(&r, 100);
    POS_EXPECT(!r.has_icon);
}

POS_TEST(bad_icon_list) {
    static PosAppsBadIcons list;
    pos_apps_bad_icons_init(&list);
    POS_EXPECT(!pos_apps_bad_icons_has(&list, "a.b.c", 1));
    pos_apps_bad_icons_add(&list, "a.b.c", 1);
    pos_apps_bad_icons_add(&list, "a.b.c", 1);  // no duplicate
    POS_EXPECT(list.count == 1);
    POS_EXPECT(pos_apps_bad_icons_has(&list, "a.b.c", 1));
    POS_EXPECT(!pos_apps_bad_icons_has(&list, "a.b.c", 2));  // repacked: checked again
    POS_EXPECT(!pos_apps_bad_icons_has(&list, "x.y.z", 1));
    POS_EXPECT(!pos_apps_bad_icons_has(&list, NULL, 1));
    char dir[16];
    for (int i = 0; i < POS_APPS_BAD_ICONS_MAX + 3; i++) {
        snprintf(dir, sizeof(dir), "d%03d", i);
        pos_apps_bad_icons_add(&list, dir, (uint32_t)i);
    }
    POS_EXPECT(list.count == POS_APPS_BAD_ICONS_MAX);
    POS_EXPECT(!pos_apps_bad_icons_has(&list, "a.b.c", 1));  // oldest dropped
    POS_EXPECT(pos_apps_bad_icons_has(&list, "d066", 66));
}

/* ---- M5 ---- */

POS_TEST(manifest_permissions) {
    PosAppRecord r = check(GOOD "}", "com.picoos.hello");
    POS_EXPECT(r.runnable);
    POS_EXPECT_EQ_INT((int)r.perms, 0);                                   // none asked for
    r = check(GOOD ",\"permissions\":[\"files.shared\"]}", "com.picoos.hello");
    POS_EXPECT(r.runnable);
    POS_EXPECT_EQ_INT((int)r.perms, (int)POS_APPS_PERM_FILES_SHARED);
    // Unknown names are ignored, the known one still counts.
    r = check(GOOD ",\"permissions\":[\"camera\",\"files.shared\",\"files.all\"]}", "com.picoos.hello");
    POS_EXPECT(r.runnable);
    POS_EXPECT_EQ_INT((int)r.perms, (int)POS_APPS_PERM_FILES_SHARED);
    r = check(GOOD ",\"permissions\":[\"camera\"]}", "com.picoos.hello");
    POS_EXPECT(r.runnable);
    POS_EXPECT_EQ_INT((int)r.perms, 0);
    // Not an array of strings: nothing granted, the app is not rejected.
    r = check(GOOD ",\"permissions\":\"files.shared\"}", "com.picoos.hello");
    POS_EXPECT(r.runnable);
    POS_EXPECT_EQ_INT((int)r.perms, 0);
    r = check(GOOD ",\"permissions\":[1,null,{\"x\":1}]}", "com.picoos.hello");
    POS_EXPECT(r.runnable);
    POS_EXPECT_EQ_INT((int)r.perms, 0);
    r = check(GOOD ",\"permissions\":[\"FILES.SHARED\"]}", "com.picoos.hello");   // names are exact
    POS_EXPECT_EQ_INT((int)r.perms, 0);
}

POS_TEST(remove_data_tree) {
    if (g_root[0] == '\0') (void)make_tree();
    char data[300], sub[340], deep[380];
    path_join(data, sizeof(data), g_root, "data_com.picoos.hello");
    make_dir(data);
    write_file(data, "count.txt", "3", 1);
    path_join(sub, sizeof(sub), data, "saves");
    make_dir(sub);
    write_file(sub, "a.bin", "abc", 3);
    write_file(sub, "b.bin", "abc", 3);
    path_join(deep, sizeof(deep), sub, "more");
    make_dir(deep);
    write_file(deep, "c.txt", "c", 1);
    POS_EXPECT(pos_apps_is_dir(data));
    POS_EXPECT_EQ_INT(pos_apps_remove_tree(data), 0);
    POS_EXPECT(!pos_apps_is_dir(data));
    POS_EXPECT_EQ_INT(pos_apps_remove_tree(data), 0);                     // already gone: fine
    POS_EXPECT_EQ_INT(pos_apps_remove_tree(""), -1);
    POS_EXPECT_EQ_INT(pos_apps_remove_tree(NULL), -1);
    POS_EXPECT(!pos_apps_is_dir(NULL));
    // A plain file goes too.
    write_file(g_root, "single.txt", "x", 1);
    char single[300];
    path_join(single, sizeof(single), g_root, "single.txt");
    POS_EXPECT_EQ_INT(pos_apps_remove_tree(single), 0);
    FILE* f = fopen(single, "rb");
    POS_EXPECT(f == NULL);
    if (f != NULL) fclose(f);
}

static const PosTestCase k_cases[] = {
    POS_CASE(manifest_permissions),
    POS_CASE(remove_data_tree),
    POS_CASE(api_parse),
    POS_CASE(id_rules),
    POS_CASE(manifest_good_with_defaults),
    POS_CASE(manifest_optional_fields),
    POS_CASE(manifest_reasons),
    POS_CASE(manifest_api_versions),
    POS_CASE(display_name_choice),
    POS_CASE(sort_by_name_then_id),
    POS_CASE(scan_directory_tree),
    POS_CASE(manifest_bad_only_for_the_manifest_itself),
    POS_CASE(icon_declaration_parsed),
    POS_CASE(icon_rule_declared_and_old_packages),
    POS_CASE(bad_icon_list),
};

const PosTestSuite pos_svc_suite_apps = POS_SUITE("apps", k_cases);
