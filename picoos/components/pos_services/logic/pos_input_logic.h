/*
 * pos_input_logic: touch and key gesture state machine (M2 spec §6.2).
 *
 * Pure logic, host-tested. The input thread feeds it one sample per loop (the
 * latest touch report, or the previous one again when nothing new was read) and
 * dispatches what comes out.
 *
 *   screen: down; move when at least 4 px from the last reported point and at
 *           least 33 ms after it (30 per second); up at the last position.
 *   keys:   remembered on press; KeyLong once after 600 ms held; KeyShort on a
 *           release before that. Sliding onto another key or onto the screen
 *           cancels the press (nothing is sent, not even on release).
 * A finger that starts on the screen stays a screen touch when it slides into the
 * key strip; its y is clamped to the screen.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pos_api.h"

#ifdef __cplusplus
extern "C" {
#endif

#define POS_INPUT_LONG_MS 600u
#define POS_INPUT_MOVE_MIN_PX 4
#define POS_INPUT_MOVE_MIN_MS 33u
#define POS_INPUT_SCREEN_W 684
#define POS_INPUT_SCREEN_H 1216

/// Key index as in pos_hal_touch: 0 left, 1 middle, 2 right, -1 screen area.
#define POS_INPUT_KEY_NONE (-1)

typedef enum {
    PosInputOutTouchDown = 1,
    PosInputOutTouchMove,
    PosInputOutTouchUp,
    PosInputOutKeyShort,
    PosInputOutKeyLong,
} PosInputOutKind;

typedef struct {
    uint8_t kind;      ///< PosInputOutKind
    int8_t key;        ///< key events: 0..2
    int16_t x;         ///< touch events
    int16_t y;
} PosInputOut;

typedef struct {
    bool down;
    bool on_key;
    bool cancelled;
    bool long_sent;
    int8_t key;
    uint32_t down_ms;
    int16_t last_x, last_y;        ///< last reported (down / move) position
    int16_t raw_x, raw_y;          ///< last sampled position
    uint32_t last_move_ms;
} PosInputLogic;

void pos_input_logic_init(PosInputLogic* s);

/// One sample. `key` is the key under the point (POS_INPUT_KEY_NONE on the
/// screen); ignored when !touched. Writes up to 2 outputs; returns how many.
int pos_input_logic_step(PosInputLogic* s, uint32_t now_ms, bool touched, int x, int y, int key,
                         PosInputOut out[2]);

/// True while a finger is down (the input thread then keeps sampling).
bool pos_input_logic_active(const PosInputLogic* s);

/* ---- Key routing (M2.3 spec §1, §2) ---- */

#define POS_INPUT_KEY_LEFT 0
#define POS_INPUT_KEY_MIDDLE 1
#define POS_INPUT_KEY_RIGHT 2

typedef enum {
    PosKeyRouteNone = 0,        ///< not a key event
    PosKeyRouteFront,           ///< deliver `event` to the foreground (app or desktop)
    PosKeyRouteAppExit,         ///< middle key with an app in front: ask it to exit
    PosKeyRouteDesktopHome,     ///< middle key on the desktop: PosSysEventHome
} PosKeyRouteKind;

typedef struct {
    PosKeyRouteKind kind;
    uint8_t type;               ///< PosEventType for PosKeyRouteFront
    uint8_t key;                ///< PosKey for PosKeyRouteFront
} PosKeyRoute;

/// What a key output means. Left short -> PosEventBack (key PosKeyLeft); left long,
/// right short / long -> PosEventKeyShort / PosEventKeyLong; middle (short or long)
/// -> the app exits, or the desktop goes home.
PosKeyRoute pos_input_route_key(const PosInputOut* o, bool app_running);

#ifdef __cplusplus
}
#endif
