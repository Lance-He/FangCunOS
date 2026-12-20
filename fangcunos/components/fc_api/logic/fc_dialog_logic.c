/*
 * Pure parts of fc_app_dialog() (M3 spec §3). See fc_dialog_logic.h.
 */
#include "fc_dialog_logic.h"

#include <string.h>

void fc_dialog_short_label(const char* label, char out[FC_DLG_LABEL_BYTES]) {
    out[0] = '\0';
    if (label == NULL) return;
    size_t i = 0;
    int chars = 0;
    while (label[i] != '\0' && chars < FC_DLG_LABEL_CHARS) {
        // One character = a lead byte and its continuation bytes (at most 4 in all).
        size_t j = i + 1;
        while (label[j] != '\0' && ((unsigned char)label[j] & 0xC0) == 0x80 && j - i < 4) j++;
        if (j >= FC_DLG_LABEL_BYTES) break;
        i = j;
        chars++;
    }
    memcpy(out, label, i);
    out[i] = '\0';
}

static FcRect rect(int x, int y, int w, int h) {
    FcRect r = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
    return r;
}

void fc_dialog_layout(bool has_title, int body_lines, bool has_cancel, FcDialogLayout* out) {
    memset(out, 0, sizeof(*out));
    if (body_lines < 0) body_lines = 0;
    if (body_lines > FC_DLG_BODY_LINES) body_lines = FC_DLG_BODY_LINES;
    const int inner_w = FC_DLG_W - 2 * FC_DLG_PAD;
    int y = FC_DLG_PAD;  // relative to the top of the frame
    int title_y = -1;
    int body_y = -1;
    if (has_title) {
        title_y = y;
        y += FC_DLG_TITLE_PX + FC_DLG_TITLE_GAP;
    }
    if (body_lines > 0) {
        body_y = y;
        y += body_lines * fc_text_line_height(FC_DLG_BODY_PX) + FC_DLG_BODY_GAP;
    }
    const int btn_y = y;
    const int h = btn_y + FC_DLG_BTN_H + FC_DLG_PAD_BOTTOM;
    const int fx = (FC_DLG_SCREEN_W - FC_DLG_W) / 2;
    const int fy = (FC_DLG_SCREEN_H - h) / 2;
    const int ix = fx + FC_DLG_PAD;

    out->frame = rect(fx, fy, FC_DLG_W, h);
    if (title_y >= 0) out->title = rect(ix, fy + title_y, inner_w, FC_DLG_TITLE_PX);
    if (body_y >= 0) {
        out->body = rect(ix, fy + body_y, inner_w, body_lines * fc_text_line_height(FC_DLG_BODY_PX));
        out->body_lines = body_lines;
    }
    if (has_cancel) {
        const int bw = (inner_w - FC_DLG_BTN_GAP) / 2;
        out->cancel = rect(ix, fy + btn_y, bw, FC_DLG_BTN_H);
        out->ok = rect(ix + inner_w - bw, fy + btn_y, bw, FC_DLG_BTN_H);
    } else {
        out->ok = rect(ix, fy + btn_y, inner_w, FC_DLG_BTN_H);
    }
}

static bool inside(FcRect r, int x, int y) {
    return r.w > 0 && r.h > 0 && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

FcDialogHit fc_dialog_hit(const FcDialogLayout* layout, int x, int y) {
    if (inside(layout->ok, x, y)) return FcDialogHitOk;
    if (inside(layout->cancel, x, y)) return FcDialogHitCancel;
    if (inside(layout->frame, x, y)) return FcDialogHitInside;
    return FcDialogHitOutside;
}

void fc_dialog_state_init(FcDialogState* st) {
    st->pressed = FcDialogHitOutside;
}

static FcDialogAction act(FcDialogActKind kind, FcDialogHit button, int result) {
    FcDialogAction a = {kind, button, result};
    return a;
}

static bool is_button(FcDialogHit h) {
    return h == FcDialogHitOk || h == FcDialogHitCancel;
}

FcDialogAction fc_dialog_on_event(FcDialogState* st, const FcDialogLayout* layout, const FcEvent* ev) {
    const FcDialogHit pressed = st->pressed;
    switch (ev->type) {
        case FcEventTouchDown: {
            const FcDialogHit h = fc_dialog_hit(layout, ev->x, ev->y);
            if (is_button(pressed) || !is_button(h)) return act(FcDialogActNone, FcDialogHitOutside, 0);
            st->pressed = h;
            return act(FcDialogActPress, h, 0);
        }
        case FcEventTouchMove:
            if (is_button(pressed) && fc_dialog_hit(layout, ev->x, ev->y) != pressed) {
                st->pressed = FcDialogHitOutside;
                return act(FcDialogActUnpress, pressed, 0);
            }
            return act(FcDialogActNone, FcDialogHitOutside, 0);
        case FcEventTouchUp:
            if (!is_button(pressed)) return act(FcDialogActNone, FcDialogHitOutside, 0);
            st->pressed = FcDialogHitOutside;
            if (fc_dialog_hit(layout, ev->x, ev->y) == pressed) {
                return act(FcDialogActClose, FcDialogHitOutside,
                           pressed == FcDialogHitOk ? FcDialogOk : FcDialogCancel);
            }
            return act(FcDialogActUnpress, pressed, 0);
        case FcEventBack:
            st->pressed = FcDialogHitOutside;
            // Back cancels; a one-button notice has nothing to cancel, so it acknowledges.
            return act(FcDialogActClose, FcDialogHitOutside, layout->cancel.w > 0 ? FcDialogCancel : FcDialogOk);
        case FcEventExit:
            st->pressed = FcDialogHitOutside;
            return act(FcDialogActClose, FcDialogHitOutside, FcDialogCancel);
        case FcEventResume:
            st->pressed = FcDialogHitOutside;
            return act(FcDialogActRedraw, FcDialogHitOutside, 0);
        default:
            // Right key, left long press, FcEventNone: ignored.
            return act(FcDialogActNone, FcDialogHitOutside, 0);
    }
}
