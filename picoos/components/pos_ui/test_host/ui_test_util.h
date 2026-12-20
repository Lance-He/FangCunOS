/*
 * Helpers shared by the pos_ui host tests.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pos_ui.h"
#include "pos_ui_sys.h"

typedef struct {
    int x0;
    int y0;
    int x1;  ///< exclusive
    int y1;  ///< exclusive
    int count;
} InkBox;

/// Bounding box of pixels that are not `bg` (count 0 when none).
InkBox ui_ink(const PosCanvas* c, uint8_t bg);
/// Same size and every pixel equal.
bool ui_canvas_equal(const PosCanvas* a, const PosCanvas* b);
/// Raw bytes equal (includes the padding nibble of odd widths).
bool ui_bytes_equal(const PosCanvas* a, const PosCanvas* b);

/// Allocator with guard bytes after every block and live/total counters.
void ui_guard_alloc_install(void);
void ui_guard_alloc_remove(void);
/// Number of blocks allocated and not freed yet.
long ui_guard_live(void);
long ui_guard_total(void);
/// False if any live block's guard bytes were overwritten.
bool ui_guard_intact(void);

/// The generated fonts in picoos/assets/fonts, loaded once (NULL if missing).
const uint8_t* ui_font_regular(size_t* size);
const uint8_t* ui_font_bold(size_t* size);
/// pos_ui_font_init() with both generated fonts.
bool ui_font_init(size_t cache_bytes);

/*
 * pos_test.h prints the expression text into a 160-byte buffer and long expressions
 * trip -Werror=format-truncation on the host. These wrappers evaluate into short
 * locals first; the failure line number still points at the check.
 */
#define CHECK(cond) \
    do { \
        const bool ok_ = (cond); \
        POS_EXPECT(ok_); \
    } while (0)
#define CHECK_EQ(got, want) \
    do { \
        const long g_ = (long)(got); \
        const long w_ = (long)(want); \
        POS_EXPECT_EQ_INT(g_, w_); \
    } while (0)
#define CHECK_REQ(cond) \
    do { \
        const bool ok_ = (cond); \
        POS_REQUIRE(ok_); \
    } while (0)
