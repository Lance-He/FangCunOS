/*
 * Host tests: JSON bodies (/hello, /info, errors, logs, apps). Every output is
 * parsed back with cJSON.
 */
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "pos_link_json.h"
#include "pos_test.h"

static void* grow(void* p, size_t n) {
    if (n == 0) {
        free(p);
        return NULL;
    }
    return realloc(p, n);
}

static int s_fail_after;  // allocations allowed before failing (-1 = never)
static void* grow_limited(void* p, size_t n) {
    if (n != 0 && s_fail_after >= 0 && s_fail_after-- == 0) return NULL;
    return grow(p, n);
}

static const PosLinkHello k_hello = { "0.4.0", "101b0a30", "a1b2c3d4e5f6", "Pico-E5F6", "RDP-G01-W", 7880 };

POS_TEST(hello_fields) {
    PosLinkJson j;
    pos_link_json_init(&j, grow);
    pos_link_json_hello(&j, &k_hello, true, false);
    POS_REQUIRE(pos_link_json_text(&j) != NULL);
    POS_EXPECT(strcmp(pos_link_json_text(&j),
                      "{\"ok\":true,\"proto\":1,\"os\":\"PicoOS\",\"os_version\":\"0.4.0\",\"build\":\"101b0a30\","
                      "\"device_id\":\"a1b2c3d4e5f6\",\"name\":\"Pico-E5F6\",\"model\":\"RDP-G01-W\","
                      "\"port\":7880,\"paired\":false}") == 0);
    pos_link_json_free(&j);
    pos_link_json_init(&j, grow);
    pos_link_json_hello(&j, &k_hello, false, true);
    cJSON* root = cJSON_Parse(pos_link_json_text(&j));
    POS_REQUIRE(root != NULL);
    POS_EXPECT(cJSON_GetObjectItem(root, "ok") == NULL);
    POS_EXPECT(cJSON_IsTrue(cJSON_GetObjectItem(root, "paired")));
    cJSON_Delete(root);
    pos_link_json_free(&j);
}

POS_TEST(device_ids_from_mac) {
    const uint8_t mac[6] = { 0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6 };
    char id[13], name[10];
    pos_link_device_ids(mac, id, name);
    POS_EXPECT(strcmp(id, "a1b2c3d4e5f6") == 0);
    POS_EXPECT(strcmp(name, "Pico-E5F6") == 0);
}

static PosLinkInfo sample_info(void) {
    PosLinkInfo in;
    memset(&in, 0, sizeof(in));
    in.os_version = "0.4.0";
    in.build = "101b0a30";
    in.api = "0.3";
    in.idf = "v6.1";
    in.partition = "ota_0";
    in.ota_slots = 2;
    in.uptime_s = 1234;
    in.reset_reason = pos_link_reset_reason_name(1);
    in.internal_free = 150000;
    in.internal_min = 19000;
    in.psram_free = 7000000;
    in.psram_min = 6800000;
    in.battery_valid = true;
    in.battery_percent = 82;
    in.card_present = in.card_mounted = in.card_detail = true;
    in.card_total = 31914983424ull;
    in.card_free = 30000000000ull;
    in.apps_bytes = 123456;
    in.ssid = "home";
    in.rssi_valid = true;
    in.rssi = -52;
    in.ip = "192.168.1.23";
    in.time_valid = true;
    in.local_unix = 1766100000u;
    in.screen_w = 684;
    in.screen_h = 1216;
    in.app = "sketch";
    in.set_sound = 1;
    in.set_lock_sec = 300;
    in.set_link = 1;
    return in;
}

POS_TEST(info_full) {
    PosLinkInfo in = sample_info();
    PosLinkJson j;
    pos_link_json_init(&j, grow);
    pos_link_json_info(&j, &in);
    cJSON* root = cJSON_Parse(pos_link_json_text(&j));
    POS_REQUIRE(root != NULL);
    POS_EXPECT(cJSON_IsTrue(cJSON_GetObjectItem(root, "ok")));
    POS_EXPECT(strcmp(cJSON_GetObjectItem(root, "reset_reason")->valuestring, "poweron") == 0);
    POS_EXPECT(strcmp(cJSON_GetObjectItem(root, "partition")->valuestring, "ota_0") == 0);
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(root, "ota_slots")->valueint, 2);
    POS_EXPECT(cJSON_IsFalse(cJSON_GetObjectItem(root, "rolled_back")));
    const cJSON* card = cJSON_GetObjectItem(root, "card");
    POS_EXPECT(cJSON_GetObjectItem(card, "total")->valuedouble == 31914983424.0);
    const cJSON* net = cJSON_GetObjectItem(root, "net");
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(net, "rssi")->valueint, -52);
    const cJSON* scr = cJSON_GetObjectItem(root, "screen");
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(scr, "w")->valueint, 684);
    POS_EXPECT(strcmp(cJSON_GetObjectItem(scr, "app")->valuestring, "sketch") == 0);
    const cJSON* set = cJSON_GetObjectItem(root, "settings");
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(set, "lock_sec")->valueint, 300);
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(set, "link")->valueint, 1);
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "mem"), "internal_min")->valueint, 19000);
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "battery"), "percent")->valueint, 82);
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "time"), "local_unix")->valuedouble, 1766100000);
    cJSON_Delete(root);
    pos_link_json_free(&j);
}

POS_TEST(info_unknown_fields_are_null) {
    PosLinkInfo in = sample_info();
    in.partition = NULL;
    in.battery_valid = false;
    in.card_mounted = false;
    in.card_detail = false;
    in.ssid = NULL;
    in.rssi_valid = false;
    in.time_valid = false;
    in.app = NULL;
    PosLinkJson j;
    pos_link_json_init(&j, grow);
    pos_link_json_info(&j, &in);
    cJSON* root = cJSON_Parse(pos_link_json_text(&j));
    POS_REQUIRE(root != NULL);
    POS_EXPECT(cJSON_IsNull(cJSON_GetObjectItem(root, "partition")));
    const cJSON* bat = cJSON_GetObjectItem(root, "battery");
    POS_EXPECT(cJSON_IsFalse(cJSON_GetObjectItem(bat, "valid")));
    POS_EXPECT(cJSON_IsNull(cJSON_GetObjectItem(bat, "percent")));
    POS_EXPECT(cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "card"), "free")));
    POS_EXPECT(cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "net"), "ssid")));
    POS_EXPECT(cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "net"), "rssi")));
    POS_EXPECT(cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "time"), "local_unix")));
    POS_EXPECT(cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "screen"), "app")));
    cJSON_Delete(root);
    pos_link_json_free(&j);
}

POS_TEST(reset_reason_names) {
    POS_EXPECT(strcmp(pos_link_reset_reason_name(0), "unknown") == 0);
    POS_EXPECT(strcmp(pos_link_reset_reason_name(4), "panic") == 0);
    POS_EXPECT(strcmp(pos_link_reset_reason_name(6), "task_wdt") == 0);
    POS_EXPECT(strcmp(pos_link_reset_reason_name(9), "brownout") == 0);
    POS_EXPECT(strcmp(pos_link_reset_reason_name(15), "cpu_lockup") == 0);
    POS_EXPECT(strcmp(pos_link_reset_reason_name(99), "unknown") == 0);
    POS_EXPECT(strcmp(pos_link_reset_reason_name(-1), "unknown") == 0);
}

POS_TEST(errors_table) {
    static const struct {
        PosLinkErr e;
        int status;
        const char* code;
    } k[] = {
        { PosLinkErrBadRequest, 400, "bad_request" }, { PosLinkErrUnauthorized, 401, "unauthorized" },
        { PosLinkErrDeclined, 403, "declined" },      { PosLinkErrNotFound, 404, "not_found" },
        { PosLinkErrBusy, 409, "busy" },              { PosLinkErrLocked, 409, "locked" },
        { PosLinkErrExpired, 410, "expired" },        { PosLinkErrTooLarge, 413, "too_large" },
        { PosLinkErrInvalid, 422, "invalid" },        { PosLinkErrRateLimited, 429, "rate_limited" },
        { PosLinkErrInternal, 500, "internal" },      { PosLinkErrNoCard, 503, "no_card" },
    };
    POS_EXPECT_EQ_INT(sizeof(k) / sizeof(k[0]), PosLinkErrCount);
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        POS_EXPECT_EQ_INT(pos_link_err_status(k[i].e), k[i].status);
        POS_EXPECT(strcmp(pos_link_err_code(k[i].e), k[i].code) == 0);
        POS_EXPECT(pos_link_err_text(k[i].e)[0] != '\0');
    }
    PosLinkJson j;
    pos_link_json_init(&j, grow);
    pos_link_json_error(&j, PosLinkErrInvalid, "电量不足 30%，请先充电");
    POS_EXPECT(strcmp(pos_link_json_text(&j),
                      "{\"ok\":false,\"error\":\"invalid\",\"message\":\"电量不足 30%，请先充电\"}") == 0);
    pos_link_json_free(&j);
    pos_link_json_init(&j, grow);
    pos_link_json_error(&j, PosLinkErrBusy, NULL);
    cJSON* root = cJSON_Parse(pos_link_json_text(&j));
    POS_REQUIRE(root != NULL);
    POS_EXPECT(strcmp(cJSON_GetObjectItem(root, "message")->valuestring, pos_link_err_text(PosLinkErrBusy)) == 0);
    cJSON_Delete(root);
    pos_link_json_free(&j);
    pos_link_json_init(&j, grow);
    pos_link_json_ok(&j);
    POS_EXPECT(strcmp(pos_link_json_text(&j), "{\"ok\":true}") == 0);
    pos_link_json_free(&j);
}

POS_TEST(log_line_to_json) {
    PosLinkJson j;
    pos_link_json_init(&j, grow);
    const PosLinkLogView l = { 1200, 51234, 'I', "pos_net", "connected ok try=1" };
    pos_link_json_log_line(&j, &l);
    POS_EXPECT(strcmp(pos_link_json_text(&j),
                      "{\"seq\":1200,\"ms\":51234,\"level\":\"I\",\"tag\":\"pos_net\",\"text\":\"connected ok try=1\"}") ==
               0);
    pos_link_json_free(&j);
    // Escapes, control characters, an unknown level, and a character cut in half.
    pos_link_json_init(&j, grow);
    const PosLinkLogView odd = { 1, 2, 'x', NULL, "a\"b\\c\td\x01" "e\xE7\x94\xBB\xE6\x9D" };
    pos_link_json_log_line(&j, &odd);
    const char* t = pos_link_json_text(&j);
    POS_REQUIRE(t != NULL);
    POS_EXPECT(strstr(t, "\"level\":\"?\"") != NULL);
    POS_EXPECT(strstr(t, "\"tag\":\"\"") != NULL);
    POS_EXPECT(strstr(t, "a\\\"b\\\\c\\td\\u0001e\xE7\x94\xBB\xEF\xBF\xBD\xEF\xBF\xBD\"") != NULL);
    cJSON* root = cJSON_Parse(t);
    POS_REQUIRE(root != NULL);
    cJSON_Delete(root);
    pos_link_json_free(&j);
    // Overlong, surrogate and out-of-range sequences are replaced.
    pos_link_json_init(&j, grow);
    pos_link_json_str(&j, "\xC0\xAF|\xED\xA0\x80|\xF4\x90\x80\x80|\xF0\x9F\x98\x80");
    POS_EXPECT(strcmp(pos_link_json_text(&j), "\"\xEF\xBF\xBD\xEF\xBF\xBD|\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD|"
                                              "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD|\xF0\x9F\x98\x80\"") == 0);
    pos_link_json_free(&j);
}

POS_TEST(logs_body) {
    PosLinkLogView lines[3];
    char texts[3][8];
    for (int i = 0; i < 3; i++) {
        snprintf(texts[i], sizeof(texts[i]), "line%d", i);
        lines[i] = (PosLinkLogView){ (uint32_t)(10 + i), (uint32_t)(100 * i), "EWI"[i], "t", texts[i] };
    }
    PosLinkJson j;
    pos_link_json_init(&j, grow);
    pos_link_json_logs(&j, lines, 3, 12, 4);
    cJSON* root = cJSON_Parse(pos_link_json_text(&j));
    POS_REQUIRE(root != NULL);
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(root, "next")->valueint, 12);
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(root, "dropped")->valueint, 4);
    const cJSON* arr = cJSON_GetObjectItem(root, "lines");
    POS_EXPECT_EQ_INT(cJSON_GetArraySize(arr), 3);
    POS_EXPECT(strcmp(cJSON_GetObjectItem(cJSON_GetArrayItem(arr, 1), "level")->valuestring, "W") == 0);
    cJSON_Delete(root);
    pos_link_json_free(&j);
    pos_link_json_init(&j, grow);
    pos_link_json_logs(&j, NULL, 0, 5, 0);
    POS_EXPECT(strcmp(pos_link_json_text(&j), "{\"ok\":true,\"next\":5,\"dropped\":0,\"lines\":[]}") == 0);
    pos_link_json_free(&j);
}

POS_TEST(apps_body) {
    PosLinkJson j;
    pos_link_json_init(&j, grow);
    pos_link_json_apps_begin(&j, NULL);
    const PosLinkAppView a = { "sketch", "sketch", "画板", "1.0.0", true, "", true, 52344, false, 0, true };
    const PosLinkAppView b = { "old", "old", "old", "", false, "需要升级系统", false, 0, true, 2, false };
    pos_link_json_app(&j, &a);
    pos_link_json_app(&j, &b);
    pos_link_json_apps_end(&j);
    cJSON* root = cJSON_Parse(pos_link_json_text(&j));
    POS_REQUIRE(root != NULL);
    POS_EXPECT(cJSON_IsNull(cJSON_GetObjectItem(root, "running")));
    const cJSON* arr = cJSON_GetObjectItem(root, "apps");
    POS_EXPECT_EQ_INT(cJSON_GetArraySize(arr), 2);
    POS_EXPECT(strcmp(cJSON_GetObjectItem(cJSON_GetArrayItem(arr, 0), "name")->valuestring, "画板") == 0);
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(cJSON_GetArrayItem(arr, 0), "bytes")->valueint, 52344);
    POS_EXPECT(cJSON_IsFalse(cJSON_GetObjectItem(cJSON_GetArrayItem(arr, 1), "runnable")));
    // M5 fields
    POS_EXPECT(cJSON_IsFalse(cJSON_GetObjectItem(cJSON_GetArrayItem(arr, 0), "disabled")));
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(cJSON_GetArrayItem(arr, 0), "crashes")->valueint, 0);
    POS_EXPECT(cJSON_IsTrue(cJSON_GetObjectItem(cJSON_GetArrayItem(arr, 0), "has_data")));
    POS_EXPECT(cJSON_IsTrue(cJSON_GetObjectItem(cJSON_GetArrayItem(arr, 1), "disabled")));
    POS_EXPECT_EQ_INT(cJSON_GetObjectItem(cJSON_GetArrayItem(arr, 1), "crashes")->valueint, 2);
    POS_EXPECT(cJSON_IsFalse(cJSON_GetObjectItem(cJSON_GetArrayItem(arr, 1), "has_data")));
    cJSON_Delete(root);
    pos_link_json_free(&j);
}

POS_TEST(out_of_memory_is_reported) {
    PosLinkJson j;
    s_fail_after = 1;  // the first buffer works, growing fails
    pos_link_json_init(&j, grow_limited);
    pos_link_json_arr_begin(&j);
    for (int i = 0; i < 200; i++) pos_link_json_str(&j, "0123456789");
    pos_link_json_arr_end(&j);
    POS_EXPECT(j.oom);
    POS_EXPECT(pos_link_json_text(&j) == NULL);
    pos_link_json_free(&j);
    s_fail_after = -1;
}

POS_TEST(apps_running_field) {
    PosLinkJson j;
    pos_link_json_init(&j, grow);
    pos_link_json_apps_begin(&j, "com.picoos.sketch");
    pos_link_json_apps_end(&j);
    POS_EXPECT(strcmp(pos_link_json_text(&j), "{\"ok\":true,\"running\":\"com.picoos.sketch\",\"apps\":[]}") == 0);
    pos_link_json_free(&j);
}

POS_TEST(app_control_result_codes) {
    // PosLinkAppResult: 0 Ok, 1 NotFound, 2 Locked, 3 Busy, 4 NotRunnable, 5 Failed
    PosLinkErr e = PosLinkErrCount;
    POS_EXPECT(pos_link_app_result(0, &e));
    POS_EXPECT_EQ_INT(e, PosLinkErrCount);  // untouched on success
    POS_EXPECT(pos_link_app_result(0, NULL));
    static const struct {
        int result;
        int status;
        const char* code;
    } k[] = {
        { 1, 404, "not_found" }, { 2, 409, "locked" },  { 3, 409, "busy" },
        { 4, 422, "invalid" },   { 5, 422, "invalid" }, { 99, 500, "internal" }, { -1, 500, "internal" },
    };
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        POS_EXPECT(!pos_link_app_result(k[i].result, &e));
        POS_EXPECT_EQ_INT(pos_link_err_status(e), k[i].status);
        POS_EXPECT(strcmp(pos_link_err_code(e), k[i].code) == 0);
    }
    POS_EXPECT(!pos_link_app_result(3, NULL));
}

static const PosTestCase k_cases[] = {
    POS_CASE(hello_fields), POS_CASE(device_ids_from_mac), POS_CASE(info_full),
    POS_CASE(info_unknown_fields_are_null), POS_CASE(reset_reason_names), POS_CASE(errors_table),
    POS_CASE(log_line_to_json), POS_CASE(logs_body), POS_CASE(apps_body), POS_CASE(out_of_memory_is_reported),
    POS_CASE(apps_running_field), POS_CASE(app_control_result_codes),
};
const PosTestSuite pos_link_suite_json = POS_SUITE("json", k_cases);
