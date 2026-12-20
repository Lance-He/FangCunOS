/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/ui/ui_menu.c (ui_key_hit_test)
 */
#include "fc_hal_keymap.h"

// Split by the pitch so the three key centres (80 / 240 / 400) sit mid-segment;
// a slight finger miss still lands in the same segment.
int fc_hal_keymap_key_at(int x, int y) {
    if (x < 0 || y < 0) return FC_HAL_KEYMAP_NONE;
    if (y < FC_HAL_KEYMAP_AREA_TOP) return FC_HAL_KEYMAP_NONE;
    int index = x / FC_HAL_KEYMAP_PITCH;
    if (index >= FC_HAL_KEYMAP_COUNT) return FC_HAL_KEYMAP_NONE;
    return index;
}
