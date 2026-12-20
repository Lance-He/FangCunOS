/*
 * Host tests for the generated whitelist (pos_api_symbols.c, M2 spec §6.6).
 */
#include <string.h>

#include "pos_api.h"
#include "pos_api_sys.h"
#include "pos_test.h"

POS_TEST(table_sorted_and_complete) {
    const size_t n = pos_api_symbol_count();
    POS_EXPECT(n >= 100);
    for (size_t i = 1; i < n; i++) {
        POS_EXPECT(strcmp(pos_api_symbol_name(i - 1), pos_api_symbol_name(i)) < 0);
    }
    POS_EXPECT(pos_api_symbol_name(n) == NULL);
    // Every entry is found by the binary search and has an address.
    for (size_t i = 0; i < n; i++) POS_EXPECT(pos_api_resolve(pos_api_symbol_name(i)) != 0);
}

POS_TEST(mapped_names) {
    POS_EXPECT(pos_api_resolve("malloc") == (uintptr_t)&pos_app_malloc);
    POS_EXPECT(pos_api_resolve("calloc") == (uintptr_t)&pos_app_calloc);
    POS_EXPECT(pos_api_resolve("realloc") == (uintptr_t)&pos_app_realloc);
    POS_EXPECT(pos_api_resolve("free") == (uintptr_t)&pos_app_free);
    POS_EXPECT(pos_api_resolve("abort") == (uintptr_t)&pos_app_abort);
    POS_EXPECT(pos_api_resolve("__assert_func") == (uintptr_t)&pos_app_assert_func);
    POS_EXPECT(pos_api_resolve("pos_app_update") == (uintptr_t)&pos_app_update);
    POS_EXPECT(pos_api_resolve("pos_app_dialog") == (uintptr_t)&pos_app_dialog);  // API 0.3
    POS_EXPECT(pos_api_resolve("pos_app_beep") == (uintptr_t)&pos_app_beep);
    POS_EXPECT(pos_api_resolve("pos_app_play") == (uintptr_t)&pos_app_play);
    POS_EXPECT(pos_api_resolve("pos_app_sound_stop") == (uintptr_t)&pos_app_sound_stop);
    POS_EXPECT(pos_api_resolve("pos_sound_app_beep") == 0);  // system side, not on the list
    POS_EXPECT(pos_api_resolve("memcpy") == (uintptr_t)&memcpy);
}

POS_TEST(not_on_the_list) {
    static const char* const k_absent[] = {
        "esp_restart", "pos_hal_display_present", "pos_canvas_alloc", "pos_ui_font_init", "xTaskCreate",
        "vTaskDelay", "fopen", "write", "open", "pos_app_malloc", "pos_canvas_copy_rect", "pos_canvas_paste_rect",
        "pos_canvas_rect_bytes", "pos_text_count_wrapped", "", "memcpy_", "MEMCPY", "zzz", "\x01",
    };
    for (size_t i = 0; i < sizeof(k_absent) / sizeof(k_absent[0]); i++) {
        POS_EXPECT(pos_api_resolve(k_absent[i]) == 0);
    }
    POS_EXPECT(pos_api_resolve(NULL) == 0);
}

static const PosTestCase k_cases[] = {
    POS_CASE(table_sorted_and_complete),
    POS_CASE(mapped_names),
    POS_CASE(not_on_the_list),
};

const PosTestSuite pos_api_suite_symbols = POS_SUITE("symbols", k_cases);
