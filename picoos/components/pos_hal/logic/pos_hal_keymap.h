/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/ui/ui_menu.h (UI_KEY_* constants)
 * and main/ui/ui_menu.c (ui_key_hit_test)
 *
 * Pure hit test for the three touch keys below the display. No hardware access and
 * no ESP-IDF headers, so it builds and is unit-tested on the host.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// The touch panel is taller than the display; three keys sit in the strip below
// the image. Measured centres are x = 80 / 240 / 400, y ~ 1500. The display ends
// at y = 1216, so 1300 as the split does not steal taps from the bottom bar.
#define POS_HAL_KEYMAP_COUNT 3
#define POS_HAL_KEYMAP_AREA_TOP 1300
#define POS_HAL_KEYMAP_PITCH 160
/// Returned outside the key strip. The key indices are 0, 1, 2 (left to right),
/// the same values as PosHalKeyLeft / Middle / Right.
#define POS_HAL_KEYMAP_NONE (-1)

/// Key index under (x, y), or POS_HAL_KEYMAP_NONE.
/// Negative coordinates are never a key (the official function took uint16_t, so a
/// negative value could not reach it).
int pos_hal_keymap_key_at(int x, int y);

#ifdef __cplusplus
}
#endif
