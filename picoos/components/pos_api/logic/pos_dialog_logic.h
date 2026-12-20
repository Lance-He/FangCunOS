/*
 * Pure parts of pos_app_dialog() (M3 spec §3): label shortening, layout, button
 * hit test, and the event -> action / result mapping. No ESP-IDF; host-tested in
 * test_host/pos_dialog_test.c. pos_api_dialog.c does the drawing and refreshing.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "pos_api.h"
#include "pos_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Layout constants (logical 684 x 1216 screen). */
#define POS_DLG_SCREEN_W 684
#define POS_DLG_SCREEN_H 1216
#define POS_DLG_W 560
#define POS_DLG_BORDER 3
#define POS_DLG_RADIUS 16
#define POS_DLG_PAD 32            ///< left / right / top padding inside the frame
#define POS_DLG_PAD_BOTTOM 28
#define POS_DLG_TITLE_PX 32       ///< bold
#define POS_DLG_TITLE_GAP 20      ///< title -> body (or buttons)
#define POS_DLG_BODY_PX 28        ///< regular
#define POS_DLG_BODY_LINES 4
#define POS_DLG_BODY_GAP 28       ///< body -> buttons
#define POS_DLG_BTN_H 72
#define POS_DLG_BTN_GAP 24        ///< between the two buttons
#define POS_DLG_BTN_RADIUS 12
#define POS_DLG_BTN_BORDER 3
#define POS_DLG_BTN_PX 30         ///< bold
#define POS_DLG_CANCEL_EDGE 8     ///< gray of the cancel button's frame
#define POS_DLG_LABEL_CHARS 6     ///< characters of a button label that are shown
#define POS_DLG_LABEL_BYTES (POS_DLG_LABEL_CHARS * 4 + 1)

typedef struct {
    PosRect frame;        ///< the whole box (saved / restored, white, framed)
    PosRect title;        ///< w == 0 when there is no title
    PosRect body;         ///< w == 0 when there is no body; h = lines * line height
    int body_lines;
    PosRect ok;
    PosRect cancel;       ///< w == 0 for a one-button notice
} PosDialogLayout;

/// Copy at most POS_DLG_LABEL_CHARS UTF-8 characters of `label` into `out`
/// (POS_DLG_LABEL_BYTES bytes). Never splits a character; NULL gives "".
void pos_dialog_short_label(const char* label, char out[POS_DLG_LABEL_BYTES]);

/// Lay out a dialog: body_lines is the wrapped line count of the body (0..4, from
/// pos_text_count_wrapped()); has_title / has_cancel say which parts exist.
void pos_dialog_layout(bool has_title, int body_lines, bool has_cancel, PosDialogLayout* out);

typedef enum {
    PosDialogHitOutside = 0,  ///< outside the frame
    PosDialogHitInside = 1,   ///< inside the frame, not on a button
    PosDialogHitOk = 2,
    PosDialogHitCancel = 3,
} PosDialogHit;

PosDialogHit pos_dialog_hit(const PosDialogLayout* layout, int x, int y);

typedef enum {
    PosDialogActNone = 0,     ///< ignore the event
    PosDialogActPress,        ///< invert `button` and refresh it (Fast)
    PosDialogActUnpress,      ///< invert `button` back and refresh it (Fast)
    PosDialogActRedraw,       ///< draw the whole dialog again and refresh (Page)
    PosDialogActClose,        ///< restore the canvas, refresh (Page), return `result`
} PosDialogActKind;

typedef struct {
    PosDialogActKind kind;
    PosDialogHit button;      ///< for Press / Unpress (Ok or Cancel)
    int result;               ///< PosDialogResult, for Close
} PosDialogAction;

typedef struct {
    PosDialogHit pressed;     ///< button under a finger that is down, or Outside
} PosDialogState;

void pos_dialog_state_init(PosDialogState* st);

/// Map one app event to what the dialog does. A button acts on release over the
/// same button; sliding off it un-presses. Back = Cancel (OK for a one-button
/// notice); Exit closes with Cancel; Resume redraws; everything else is ignored.
/// Close and Redraw clear the pressed state (the caller does not invert back).
PosDialogAction pos_dialog_on_event(PosDialogState* st, const PosDialogLayout* layout, const PosEvent* ev);

#ifdef __cplusplus
}
#endif
