/*
 * Host tests for logic/pos_hal_keymap.c (M1 spec §5.6).
 */
#include "pos_hal_keymap.h"
#include "pos_test.h"

POS_TEST(key_strip_top_edge) {
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(80, 1299), POS_HAL_KEYMAP_NONE);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(80, 1300), 0);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(240, 1299), POS_HAL_KEYMAP_NONE);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(240, 1300), 1);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(400, 1299), POS_HAL_KEYMAP_NONE);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(400, 1300), 2);
}

POS_TEST(key_x_boundaries) {
    const int y = 1500;
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(0, y), 0);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(159, y), 0);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(160, y), 1);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(319, y), 1);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(320, y), 2);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(479, y), 2);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(480, y), POS_HAL_KEYMAP_NONE);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(683, y), POS_HAL_KEYMAP_NONE);
}

POS_TEST(key_negative_coordinates) {
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(-1, 1500), POS_HAL_KEYMAP_NONE);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(-160, 1500), POS_HAL_KEYMAP_NONE);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(80, -1), POS_HAL_KEYMAP_NONE);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(-1, -1), POS_HAL_KEYMAP_NONE);
}

POS_TEST(key_display_area_is_not_a_key) {
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(0, 0), POS_HAL_KEYMAP_NONE);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(342, 608), POS_HAL_KEYMAP_NONE);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(80, 1215), POS_HAL_KEYMAP_NONE);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(80, 1216), POS_HAL_KEYMAP_NONE);
}

POS_TEST(key_far_below_still_a_key) {
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(80, 4095), 0);
    POS_EXPECT_EQ_INT(pos_hal_keymap_key_at(400, 32767), 2);
}

static const PosTestCase k_cases[] = {
    POS_CASE(key_strip_top_edge),
    POS_CASE(key_x_boundaries),
    POS_CASE(key_negative_coordinates),
    POS_CASE(key_display_area_is_not_a_key),
    POS_CASE(key_far_below_still_a_key),
};

const PosTestSuite pos_hal_suite_keymap = POS_SUITE("keymap", k_cases);
