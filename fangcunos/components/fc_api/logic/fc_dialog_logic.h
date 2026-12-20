/*
 * Pure parts of fc_app_dialog() (M3 spec §3): label shortening, layout, button
 * hit test, and the event -> action / result mapping. No ESP-IDF; host-tested in
 * test_host/fc_dialog_test.c. fc_api_dialog.c does the drawing and refreshing.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "fc_api.h"
#include "fc_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Layout constants (logical 684 x 1216 screen). */
#define FC_DLG_SCREEN_W 684
#define FC_DLG_SCREEN_H 1216
#define FC_DLG_W 560
#define FC_DLG_BORDER 3
#define FC_DLG_RADIUS 16
#define FC_DLG_PAD 32            ///< left / right / top padding inside the frame
#define FC_DLG_PAD_BOTTOM 28
#define FC_DLG_TITLE_PX 32       ///< bold
#define FC_DLG_TITLE_GAP 20      ///< title -> body (or buttons)
#define FC_DLG_BODY_PX 28        ///< regular
#define FC_DLG_BODY_LINES 4
#define FC_DLG_BODY_GAP 28       ///< body -> buttons
#define FC_DLG_BTN_H 72
#define FC_DLG_BTN_GAP 24        ///< between the two buttons
#define FC_DLG_BTN_RADIUS 12
#define FC_DLG_BTN_BORDER 3
#define FC_DLG_BTN_PX 30         ///< bold
#define FC_DLG_CANCEL_EDGE 8     ///< gray of the cancel button's frame
#define FC_DLG_LABEL_CHARS 6     ///< characters of a button label that are shown
#define FC_DLG_LABEL_BYTES (FC_DLG_LABEL_CHARS * 4 + 1)

typedef struct {
    FcRect frame;        ///< the whole box (saved / restored, white, framed)
    FcRect title;        ///< w == 0 when there is no title
    FcRect body;         ///< w == 0 when there is no body; h = lines * line height
    int body_lines;
    FcRect ok;
    FcRect cancel;       ///< w == 0 for a one-button notice
} FcDialogLayout;

/// Copy at most FC_DLG_LABEL_CHARS UTF-8 characters of `label` into `out`
/// (FC_DLG_LABEL_BYTES bytes). Never splits a character; NULL gives "".
void fc_dialog_short_label(const char* label, char out[FC_DLG_LABEL_BYTES]);

/// Lay out a dialog: body_lines is the wrapped line count of the body (0..4, from
/// fc_text_count_wrapped()); has_title / has_cancel say which parts exist.
void fc_dialog_layout(bool has_title, int body_lines, bool has_cancel, FcDialogLayout* out);

typedef enum {
    FcDialogHitOutside = 0,  ///< outside the frame
    FcDialogHitInside = 1,   ///< inside the frame, not on a button
    FcDialogHitOk = 2,
    FcDialogHitCancel = 3,
} FcDialogHit;

FcDialogHit fc_dialog_hit(const FcDialogLayout* layout, int x, int y);

typedef enum {
    FcDialogActNone = 0,     ///< ignore the event
    FcDialogActPress,        ///< invert `button` and refresh it (Fast)
    FcDialogActUnpress,      ///< invert `button` back and refresh it (Fast)
    FcDialogActRedraw,       ///< draw the whole dialog again and refresh (Page)
    FcDialogActClose,        ///< restore the canvas, refresh (Page), return `result`
} FcDialogActKind;

typedef struct {
    FcDialogActKind kind;
    FcDialogHit button;      ///< for Press / Unpress (Ok or Cancel)
    int result;               ///< FcDialogResult, for Close
} FcDialogAction;

typedef struct {
    FcDialogHit pressed;     ///< button under a finger that is down, or Outside
} FcDialogState;

void fc_dialog_state_init(FcDialogState* st);

/// Map one app event to what the dialog does. A button acts on release over the
/// same button; sliding off it un-presses. Back = Cancel (OK for a one-button
/// notice); Exit closes with Cancel; Resume redraws; everything else is ignored.
/// Close and Redraw clear the pressed state (the caller does not invert back).
FcDialogAction fc_dialog_on_event(FcDialogState* st, const FcDialogLayout* layout, const FcEvent* ev);

#ifdef __cplusplus
}
#endif
