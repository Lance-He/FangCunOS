/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/ui/ui_menu.c (ui_key_hit_test)
 */
#include "pos_hal_keymap.h"

// Split by the pitch so the three key centres (80 / 240 / 400) sit mid-segment;
// a slight finger miss still lands in the same segment.
int pos_hal_keymap_key_at(int x, int y) {
    if (x < 0 || y < 0) return POS_HAL_KEYMAP_NONE;
    if (y < POS_HAL_KEYMAP_AREA_TOP) return POS_HAL_KEYMAP_NONE;
    int index = x / POS_HAL_KEYMAP_PITCH;
    if (index >= POS_HAL_KEYMAP_COUNT) return POS_HAL_KEYMAP_NONE;
    return index;
}
