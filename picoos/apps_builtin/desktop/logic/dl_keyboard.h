/*
 * On-screen keyboard of the password page (M2.2 spec §5.4): layout, hit testing
 * and input. Pure logic, host-tested.
 *
 * Five rows from y = 600, keys 96 high, rows 10 apart:
 *   1  1 2 3 4 5 6 7 8 9 0        10 keys, 60 wide, 6 apart, x from 9
 *   2  q w e r t y u i o p        same
 *   3   a s d f g h j k l         9 keys centred (x from 48)
 *   4  ⇧ z x c v b n m ⌫          ⇧ and ⌫ 93 wide, 7 letters, centred (x from 15)
 *   5  [符号] [  空格  ] [连接]    140 / 324 / 170, 12 apart, centred (x from 13)
 * Symbols: rows 1–3 `! @ # $ % ^ & * ( )`, `- _ = + [ ] { } ; :`, `' " , . < > / ? \`;
 * row 4 `~` and `|` in the first two letter places and ⌫ where it was; row 5's left
 * key reads "字母".
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "desktop_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DL_KB_Y 600
#define DL_KB_KEY_H 96
#define DL_KB_ROW_STEP 106                  ///< 96 + 10
#define DL_KB_ROWS 5
#define DL_KB_KEY_W 60
#define DL_KB_KEY_GAP 6
#define DL_KB_FULL_ROW_X 9                  ///< rows of 10 keys: 9 + 10 x 60 + 9 x 6 = 663
#define DL_KB_WIDE_W 93                     ///< ⇧ and ⌫
#define DL_KB_MODE_W 140
#define DL_KB_SPACE_W 324
#define DL_KB_CONNECT_W 170
#define DL_KB_BOTTOM_GAP 12
#define DL_KB_RADIUS 8
#define DL_KB_LINE 2
#define DL_KB_TEXT_SIZE 34
#define DL_KB_MAX_KEYS 41
/// Everything the keyboard draws: the Fast area for a relayout.
#define DL_KB_AREA ((DlRect){ 0, DL_KB_Y, DL_SCREEN_W, DL_KB_ROWS * DL_KB_ROW_STEP - 10 })

#define DL_PASS_MAX 64                      ///< bytes, = POS_NET_PASS_MAX

typedef enum {
    DlKbLetters = 0,
    DlKbSymbols = 1,
} DlKbLayout;

typedef enum {
    DlKeyChar = 0,
    DlKeyShift,
    DlKeyBack,
    DlKeyMode,      ///< "符号" / "字母"
    DlKeySpace,
    DlKeyConnect,
} DlKeyKind;

typedef struct {
    DlRect r;
    DlKeyKind kind;
    char ch;        ///< DlKeyChar: the lowercase / symbol character
} DlKey;

/// Keys of `layout`, row by row, left to right. Returns the count.
int dl_kb_layout(DlKbLayout layout, DlKey* out, int max);
/// Index into dl_kb_layout(layout) of the key at (x, y), or -1.
int dl_kb_hit(DlKbLayout layout, int x, int y);

typedef enum {
    DlShiftOff = 0,
    DlShiftOnce,    ///< next letter upper case, then back to Off
    DlShiftLock,    ///< upper case until ⇧ again
} DlShift;

typedef struct {
    char text[DL_PASS_MAX + 1];
    int len;
    DlShift shift;
    DlKbLayout layout;
    bool hidden;    ///< show "*" instead of the characters
} DlKbInput;

/// What a key press changed.
enum {
    DlKbChangedNone = 0,
    DlKbChangedText = 1,       ///< the input box needs redrawing
    DlKbChangedLayout = 2,     ///< the keyboard needs redrawing (shift, layout)
    DlKbConnect = 4,           ///< "连接" with a non-empty password
};

void dl_kb_reset(DlKbInput* in);
/// Apply key `index` of the current layout. Returns DlKbChanged* / DlKbConnect flags.
int dl_kb_press(DlKbInput* in, int index);
/// Label of `key` as it is drawn now ("a" / "A" / "⇧" / "⌫" / "符号" ...).
void dl_kb_label(const DlKbInput* in, const DlKey* key, char* out, size_t size);
/// True when "连接" can be pressed.
bool dl_kb_can_connect(const DlKbInput* in);
/// The input box text: the characters, or one "*" per character when hidden.
void dl_kb_display(const DlKbInput* in, char* out, size_t size);

#ifdef __cplusplus
}
#endif
