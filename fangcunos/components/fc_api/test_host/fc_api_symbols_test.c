/*
 * Host tests for the generated whitelist (fc_api_symbols.c, M2 spec §6.6).
 */
#include <string.h>

#include "fc_api.h"
#include "fc_api_sys.h"
#include "fc_test.h"

FC_TEST(table_sorted_and_complete) {
    const size_t n = fc_api_symbol_count();
    FC_EXPECT(n >= 100);
    for (size_t i = 1; i < n; i++) {
        FC_EXPECT(strcmp(fc_api_symbol_name(i - 1), fc_api_symbol_name(i)) < 0);
    }
    FC_EXPECT(fc_api_symbol_name(n) == NULL);
    // Every entry is found by the binary search and has an address.
    for (size_t i = 0; i < n; i++) FC_EXPECT(fc_api_resolve(fc_api_symbol_name(i)) != 0);
}

FC_TEST(mapped_names) {
    FC_EXPECT(fc_api_resolve("malloc") == (uintptr_t)&fc_app_malloc);
    FC_EXPECT(fc_api_resolve("calloc") == (uintptr_t)&fc_app_calloc);
    FC_EXPECT(fc_api_resolve("realloc") == (uintptr_t)&fc_app_realloc);
    FC_EXPECT(fc_api_resolve("free") == (uintptr_t)&fc_app_free);
    FC_EXPECT(fc_api_resolve("abort") == (uintptr_t)&fc_app_abort);
    FC_EXPECT(fc_api_resolve("__assert_func") == (uintptr_t)&fc_app_assert_func);
    FC_EXPECT(fc_api_resolve("fc_app_update") == (uintptr_t)&fc_app_update);
    FC_EXPECT(fc_api_resolve("fc_app_dialog") == (uintptr_t)&fc_app_dialog);  // API 0.3
    FC_EXPECT(fc_api_resolve("fc_app_beep") == (uintptr_t)&fc_app_beep);
    FC_EXPECT(fc_api_resolve("fc_app_play") == (uintptr_t)&fc_app_play);
    FC_EXPECT(fc_api_resolve("fc_app_sound_stop") == (uintptr_t)&fc_app_sound_stop);
    FC_EXPECT(fc_api_resolve("fc_sound_app_beep") == 0);  // system side, not on the list
    FC_EXPECT(fc_api_resolve("memcpy") == (uintptr_t)&memcpy);
}

FC_TEST(not_on_the_list) {
    static const char* const k_absent[] = {
        "esp_restart", "fc_hal_display_present", "fc_canvas_alloc", "fc_ui_font_init", "xTaskCreate",
        "vTaskDelay", "fopen", "write", "open", "fc_app_malloc", "fc_canvas_copy_rect", "fc_canvas_paste_rect",
        "fc_canvas_rect_bytes", "fc_text_count_wrapped", "", "memcpy_", "MEMCPY", "zzz", "\x01",
    };
    for (size_t i = 0; i < sizeof(k_absent) / sizeof(k_absent[0]); i++) {
        FC_EXPECT(fc_api_resolve(k_absent[i]) == 0);
    }
    FC_EXPECT(fc_api_resolve(NULL) == 0);
}

static const FcTestCase k_cases[] = {
    FC_CASE(table_sorted_and_complete),
    FC_CASE(mapped_names),
    FC_CASE(not_on_the_list),
};

const FcTestSuite fc_api_suite_symbols = FC_SUITE("symbols", k_cases);
