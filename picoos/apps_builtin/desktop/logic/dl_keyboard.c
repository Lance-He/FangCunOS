/*
 * On-screen keyboard, see dl_keyboard.h.
 */
#include "dl_keyboard.h"

#include <stdio.h>
#include <string.h>

static const char* const k_letters[4] = { "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm" };
static const char* const k_symbols[3] = { "!@#$%^&*()", "-_=+[]{};:", "'\",.<>/?\\" };

static int row_y(int row) {
    return DL_KB_Y + row * DL_KB_ROW_STEP;
}

static int add(DlKey* out, int n, int max, int x, int y, int w, DlKeyKind kind, char ch) {
    if (n < max) out[n] = (DlKey){ { x, y, w, DL_KB_KEY_H }, kind, ch };
    return n + 1;
}

/// A row of single-character keys: full rows from x = 9 (spec §5.4), shorter rows
/// centred.
static int char_row(DlKey* out, int n, int max, int row, const char* chars) {
    const int count = (int)strlen(chars);
    const int width = count * DL_KB_KEY_W + (count - 1) * DL_KB_KEY_GAP;
    const int x0 = count >= 10 ? DL_KB_FULL_ROW_X : (DL_SCREEN_W - width) / 2;
    for (int i = 0; i < count; i++) {
        n = add(out, n, max, x0 + i * (DL_KB_KEY_W + DL_KB_KEY_GAP), row_y(row), DL_KB_KEY_W, DlKeyChar, chars[i]);
    }
    return n;
}

int dl_kb_layout(DlKbLayout layout, DlKey* out, int max) {
    int n = 0;
    const char* const* rows = layout == DlKbSymbols ? k_symbols : k_letters;
    for (int r = 0; r < 3; r++) n = char_row(out, n, max, r, rows[r]);

    // Row 4: ⇧, 7 letters, ⌫ (symbols: ~ and | in the first two letter places).
    const int row4_w = 2 * DL_KB_WIDE_W + 7 * DL_KB_KEY_W + 8 * DL_KB_KEY_GAP;
    const int x4 = (DL_SCREEN_W - row4_w) / 2;
    const int letters_x = x4 + DL_KB_WIDE_W + DL_KB_KEY_GAP;
    const int y4 = row_y(3);
    if (layout == DlKbLetters) {
        n = add(out, n, max, x4, y4, DL_KB_WIDE_W, DlKeyShift, 0);
        for (int i = 0; i < 7; i++) {
            n = add(out, n, max, letters_x + i * (DL_KB_KEY_W + DL_KB_KEY_GAP), y4, DL_KB_KEY_W, DlKeyChar,
                    k_letters[3][i]);
        }
    } else {
        n = add(out, n, max, letters_x, y4, DL_KB_KEY_W, DlKeyChar, '~');
        n = add(out, n, max, letters_x + DL_KB_KEY_W + DL_KB_KEY_GAP, y4, DL_KB_KEY_W, DlKeyChar, '|');
    }
    n = add(out, n, max, letters_x + 7 * (DL_KB_KEY_W + DL_KB_KEY_GAP), y4, DL_KB_WIDE_W, DlKeyBack, 0);

    // Row 5: mode, space, connect.
    const int row5_w = DL_KB_MODE_W + DL_KB_SPACE_W + DL_KB_CONNECT_W + 2 * DL_KB_BOTTOM_GAP;
    int x = (DL_SCREEN_W - row5_w) / 2;
    const int y5 = row_y(4);
    n = add(out, n, max, x, y5, DL_KB_MODE_W, DlKeyMode, 0);
    x += DL_KB_MODE_W + DL_KB_BOTTOM_GAP;
    n = add(out, n, max, x, y5, DL_KB_SPACE_W, DlKeySpace, ' ');
    x += DL_KB_SPACE_W + DL_KB_BOTTOM_GAP;
    n = add(out, n, max, x, y5, DL_KB_CONNECT_W, DlKeyConnect, 0);
    return n < max ? n : max;
}

int dl_kb_hit(DlKbLayout layout, int x, int y) {
    DlKey keys[DL_KB_MAX_KEYS];
    const int n = dl_kb_layout(layout, keys, DL_KB_MAX_KEYS);
    for (int i = 0; i < n; i++) {
        if (dl_rect_contains(keys[i].r, x, y)) return i;
    }
    return -1;
}

void dl_kb_reset(DlKbInput* in) {
    memset(in, 0, sizeof *in);
}

static bool append(DlKbInput* in, char c) {
    if (in->len >= DL_PASS_MAX) return false;
    in->text[in->len++] = c;
    in->text[in->len] = '\0';
    return true;
}

int dl_kb_press(DlKbInput* in, int index) {
    DlKey keys[DL_KB_MAX_KEYS];
    const int n = dl_kb_layout(in->layout, keys, DL_KB_MAX_KEYS);
    if (index < 0 || index >= n) return DlKbChangedNone;
    const DlKey* k = &keys[index];
    switch (k->kind) {
    case DlKeyChar: {
        char c = k->ch;
        const bool letter = c >= 'a' && c <= 'z';
        if (letter && in->shift != DlShiftOff) c = (char)(c - 'a' + 'A');
        if (!append(in, c)) return DlKbChangedNone;
        if (letter && in->shift == DlShiftOnce) {
            in->shift = DlShiftOff;
            return DlKbChangedText | DlKbChangedLayout;
        }
        return DlKbChangedText;
    }
    case DlKeySpace:
        return append(in, ' ') ? DlKbChangedText : DlKbChangedNone;
    case DlKeyBack:
        if (in->len == 0) return DlKbChangedNone;
        in->text[--in->len] = '\0';
        return DlKbChangedText;
    case DlKeyShift:
        in->shift = in->shift == DlShiftOff ? DlShiftOnce : in->shift == DlShiftOnce ? DlShiftLock : DlShiftOff;
        return DlKbChangedLayout;
    case DlKeyMode:
        in->layout = in->layout == DlKbLetters ? DlKbSymbols : DlKbLetters;
        in->shift = DlShiftOff;
        return DlKbChangedLayout;
    case DlKeyConnect:
        return dl_kb_can_connect(in) ? DlKbConnect : DlKbChangedNone;
    }
    return DlKbChangedNone;
}

void dl_kb_label(const DlKbInput* in, const DlKey* key, char* out, size_t size) {
    switch (key->kind) {
    case DlKeyChar: {
        char c = key->ch;
        if (c >= 'a' && c <= 'z' && in->shift != DlShiftOff) c = (char)(c - 'a' + 'A');
        snprintf(out, size, "%c", c);
        break;
    }
    case DlKeyShift: snprintf(out, size, "⇧"); break;
    case DlKeyBack: snprintf(out, size, "⌫"); break;
    case DlKeyMode: snprintf(out, size, "%s", in->layout == DlKbLetters ? "符号" : "字母"); break;
    case DlKeySpace: snprintf(out, size, "空格"); break;
    case DlKeyConnect: snprintf(out, size, "连接"); break;
    }
}

bool dl_kb_can_connect(const DlKbInput* in) {
    return in->len > 0;
}

void dl_kb_display(const DlKbInput* in, char* out, size_t size) {
    if (size == 0) return;
    if (!in->hidden) {
        snprintf(out, size, "%s", in->text);
        return;
    }
    // '*' rather than U+2022: the UI font source has no bullet glyph (gen_ui_font.py).
    size_t pos = 0;
    for (int i = 0; i < in->len && pos + 1 < size; i++) out[pos++] = '*';
    out[pos] = '\0';
}
