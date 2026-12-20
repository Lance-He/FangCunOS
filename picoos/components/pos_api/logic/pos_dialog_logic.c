/*
 * Pure parts of pos_app_dialog() (M3 spec §3). See pos_dialog_logic.h.
 */
#include "pos_dialog_logic.h"

#include <string.h>

void pos_dialog_short_label(const char* label, char out[POS_DLG_LABEL_BYTES]) {
    out[0] = '\0';
    if (label == NULL) return;
    size_t i = 0;
    int chars = 0;
    while (label[i] != '\0' && chars < POS_DLG_LABEL_CHARS) {
        // One character = a lead byte and its continuation bytes (at most 4 in all).
        size_t j = i + 1;
        while (label[j] != '\0' && ((unsigned char)label[j] & 0xC0) == 0x80 && j - i < 4) j++;
        if (j >= POS_DLG_LABEL_BYTES) break;
        i = j;
        chars++;
    }
    memcpy(out, label, i);
    out[i] = '\0';
}

static PosRect rect(int x, int y, int w, int h) {
    PosRect r = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
    return r;
}

void pos_dialog_layout(bool has_title, int body_lines, bool has_cancel, PosDialogLayout* out) {
    memset(out, 0, sizeof(*out));
    if (body_lines < 0) body_lines = 0;
    if (body_lines > POS_DLG_BODY_LINES) body_lines = POS_DLG_BODY_LINES;
    const int inner_w = POS_DLG_W - 2 * POS_DLG_PAD;
    int y = POS_DLG_PAD;  // relative to the top of the frame
    int title_y = -1;
    int body_y = -1;
    if (has_title) {
        title_y = y;
        y += POS_DLG_TITLE_PX + POS_DLG_TITLE_GAP;
    }
    if (body_lines > 0) {
        body_y = y;
        y += body_lines * pos_text_line_height(POS_DLG_BODY_PX) + POS_DLG_BODY_GAP;
    }
    const int btn_y = y;
    const int h = btn_y + POS_DLG_BTN_H + POS_DLG_PAD_BOTTOM;
    const int fx = (POS_DLG_SCREEN_W - POS_DLG_W) / 2;
    const int fy = (POS_DLG_SCREEN_H - h) / 2;
    const int ix = fx + POS_DLG_PAD;

    out->frame = rect(fx, fy, POS_DLG_W, h);
    if (title_y >= 0) out->title = rect(ix, fy + title_y, inner_w, POS_DLG_TITLE_PX);
    if (body_y >= 0) {
        out->body = rect(ix, fy + body_y, inner_w, body_lines * pos_text_line_height(POS_DLG_BODY_PX));
        out->body_lines = body_lines;
    }
    if (has_cancel) {
        const int bw = (inner_w - POS_DLG_BTN_GAP) / 2;
        out->cancel = rect(ix, fy + btn_y, bw, POS_DLG_BTN_H);
        out->ok = rect(ix + inner_w - bw, fy + btn_y, bw, POS_DLG_BTN_H);
    } else {
        out->ok = rect(ix, fy + btn_y, inner_w, POS_DLG_BTN_H);
    }
}

static bool inside(PosRect r, int x, int y) {
    return r.w > 0 && r.h > 0 && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

PosDialogHit pos_dialog_hit(const PosDialogLayout* layout, int x, int y) {
    if (inside(layout->ok, x, y)) return PosDialogHitOk;
    if (inside(layout->cancel, x, y)) return PosDialogHitCancel;
    if (inside(layout->frame, x, y)) return PosDialogHitInside;
    return PosDialogHitOutside;
}

void pos_dialog_state_init(PosDialogState* st) {
    st->pressed = PosDialogHitOutside;
}

static PosDialogAction act(PosDialogActKind kind, PosDialogHit button, int result) {
    PosDialogAction a = {kind, button, result};
    return a;
}

static bool is_button(PosDialogHit h) {
    return h == PosDialogHitOk || h == PosDialogHitCancel;
}

PosDialogAction pos_dialog_on_event(PosDialogState* st, const PosDialogLayout* layout, const PosEvent* ev) {
    const PosDialogHit pressed = st->pressed;
    switch (ev->type) {
        case PosEventTouchDown: {
            const PosDialogHit h = pos_dialog_hit(layout, ev->x, ev->y);
            if (is_button(pressed) || !is_button(h)) return act(PosDialogActNone, PosDialogHitOutside, 0);
            st->pressed = h;
            return act(PosDialogActPress, h, 0);
        }
        case PosEventTouchMove:
            if (is_button(pressed) && pos_dialog_hit(layout, ev->x, ev->y) != pressed) {
                st->pressed = PosDialogHitOutside;
                return act(PosDialogActUnpress, pressed, 0);
            }
            return act(PosDialogActNone, PosDialogHitOutside, 0);
        case PosEventTouchUp:
            if (!is_button(pressed)) return act(PosDialogActNone, PosDialogHitOutside, 0);
            st->pressed = PosDialogHitOutside;
            if (pos_dialog_hit(layout, ev->x, ev->y) == pressed) {
                return act(PosDialogActClose, PosDialogHitOutside,
                           pressed == PosDialogHitOk ? PosDialogOk : PosDialogCancel);
            }
            return act(PosDialogActUnpress, pressed, 0);
        case PosEventBack:
            st->pressed = PosDialogHitOutside;
            // Back cancels; a one-button notice has nothing to cancel, so it acknowledges.
            return act(PosDialogActClose, PosDialogHitOutside, layout->cancel.w > 0 ? PosDialogCancel : PosDialogOk);
        case PosEventExit:
            st->pressed = PosDialogHitOutside;
            return act(PosDialogActClose, PosDialogHitOutside, PosDialogCancel);
        case PosEventResume:
            st->pressed = PosDialogHitOutside;
            return act(PosDialogActRedraw, PosDialogHitOutside, 0);
        default:
            // Right key, left long press, PosEventNone: ignored.
            return act(PosDialogActNone, PosDialogHitOutside, 0);
    }
}
