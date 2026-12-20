/*
 * Host tests for logic/fc_hal_keymap.c (M1 spec §5.6).
 */
#include "fc_hal_keymap.h"
#include "fc_test.h"

FC_TEST(key_strip_top_edge) {
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(80, 1299), FC_HAL_KEYMAP_NONE);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(80, 1300), 0);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(240, 1299), FC_HAL_KEYMAP_NONE);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(240, 1300), 1);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(400, 1299), FC_HAL_KEYMAP_NONE);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(400, 1300), 2);
}

FC_TEST(key_x_boundaries) {
    const int y = 1500;
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(0, y), 0);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(159, y), 0);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(160, y), 1);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(319, y), 1);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(320, y), 2);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(479, y), 2);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(480, y), FC_HAL_KEYMAP_NONE);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(683, y), FC_HAL_KEYMAP_NONE);
}

FC_TEST(key_negative_coordinates) {
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(-1, 1500), FC_HAL_KEYMAP_NONE);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(-160, 1500), FC_HAL_KEYMAP_NONE);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(80, -1), FC_HAL_KEYMAP_NONE);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(-1, -1), FC_HAL_KEYMAP_NONE);
}

FC_TEST(key_display_area_is_not_a_key) {
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(0, 0), FC_HAL_KEYMAP_NONE);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(342, 608), FC_HAL_KEYMAP_NONE);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(80, 1215), FC_HAL_KEYMAP_NONE);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(80, 1216), FC_HAL_KEYMAP_NONE);
}

FC_TEST(key_far_below_still_a_key) {
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(80, 4095), 0);
    FC_EXPECT_EQ_INT(fc_hal_keymap_key_at(400, 32767), 2);
}

static const FcTestCase k_cases[] = {
    FC_CASE(key_strip_top_edge),
    FC_CASE(key_x_boundaries),
    FC_CASE(key_negative_coordinates),
    FC_CASE(key_display_area_is_not_a_key),
    FC_CASE(key_far_below_still_a_key),
};

const FcTestSuite fc_hal_suite_keymap = FC_SUITE("keymap", k_cases);
