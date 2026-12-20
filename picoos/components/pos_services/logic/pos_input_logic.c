/*
 * pos_input_logic: see pos_input_logic.h.
 */
#include "pos_input_logic.h"

#include <stddef.h>
#include <string.h>

void pos_input_logic_init(PosInputLogic* s) {
    if (s == NULL) return;
    memset(s, 0, sizeof(*s));
    s->key = POS_INPUT_KEY_NONE;
}

bool pos_input_logic_active(const PosInputLogic* s) { return s != NULL && s->down; }

static int16_t clamp16(int v, int lo, int hi) {
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return (int16_t)v;
}

static int emit(PosInputOut out[2], int n, PosInputOutKind kind, int key, int x, int y) {
    out[n].kind = (uint8_t)kind;
    out[n].key = (int8_t)key;
    out[n].x = (int16_t)x;
    out[n].y = (int16_t)y;
    return n + 1;
}

int pos_input_logic_step(PosInputLogic* s, uint32_t now_ms, bool touched, int x, int y, int key,
                         PosInputOut out[2]) {
    if (s == NULL || out == NULL) return 0;
    int n = 0;
    if (touched && (key < 0 || key > 2)) key = POS_INPUT_KEY_NONE;

    if (!s->down) {
        if (!touched) return 0;
        s->down = true;
        s->down_ms = now_ms;
        s->cancelled = false;
        s->long_sent = false;
        if (key != POS_INPUT_KEY_NONE) {
            s->on_key = true;
            s->key = (int8_t)key;
            return 0;
        }
        s->on_key = false;
        s->key = POS_INPUT_KEY_NONE;
        s->raw_x = s->last_x = clamp16(x, 0, POS_INPUT_SCREEN_W - 1);
        s->raw_y = s->last_y = clamp16(y, 0, POS_INPUT_SCREEN_H - 1);
        s->last_move_ms = now_ms;
        return emit(out, n, PosInputOutTouchDown, POS_INPUT_KEY_NONE, s->last_x, s->last_y);
    }

    if (s->on_key) {
        if (touched && key != s->key) s->cancelled = true;
        const bool held_long = (uint32_t)(now_ms - s->down_ms) >= POS_INPUT_LONG_MS;
        if (!s->cancelled && !s->long_sent && held_long) {
            s->long_sent = true;
            n = emit(out, n, PosInputOutKeyLong, s->key, 0, 0);
        }
        if (!touched) {
            if (!s->cancelled && !s->long_sent) n = emit(out, n, PosInputOutKeyShort, s->key, 0, 0);
            s->down = false;
            s->on_key = false;
            s->key = POS_INPUT_KEY_NONE;
        }
        return n;
    }

    // Screen touch.
    if (touched) {
        s->raw_x = clamp16(x, 0, POS_INPUT_SCREEN_W - 1);
        s->raw_y = clamp16(y, 0, POS_INPUT_SCREEN_H - 1);
        const int dx = s->raw_x - s->last_x;
        const int dy = s->raw_y - s->last_y;
        const bool far = dx * dx + dy * dy >= POS_INPUT_MOVE_MIN_PX * POS_INPUT_MOVE_MIN_PX;
        const bool late = (uint32_t)(now_ms - s->last_move_ms) >= POS_INPUT_MOVE_MIN_MS;
        if (far && late) {
            s->last_x = s->raw_x;
            s->last_y = s->raw_y;
            s->last_move_ms = now_ms;
            n = emit(out, n, PosInputOutTouchMove, POS_INPUT_KEY_NONE, s->last_x, s->last_y);
        }
        return n;
    }
    s->down = false;
    return emit(out, n, PosInputOutTouchUp, POS_INPUT_KEY_NONE, s->raw_x, s->raw_y);
}

PosKeyRoute pos_input_route_key(const PosInputOut* o, bool app_running) {
    PosKeyRoute r = { PosKeyRouteNone, 0, PosKeyNone };
    if (o == NULL || (o->kind != PosInputOutKeyShort && o->kind != PosInputOutKeyLong)) return r;
    const bool is_long = o->kind == PosInputOutKeyLong;
    switch (o->key) {
        case POS_INPUT_KEY_MIDDLE:
            // Short and long press are the same "home" key; the one exit an app cannot stop.
            r.kind = app_running ? PosKeyRouteAppExit : PosKeyRouteDesktopHome;
            return r;
        case POS_INPUT_KEY_LEFT:
            r.kind = PosKeyRouteFront;
            r.key = PosKeyLeft;
            r.type = is_long ? PosEventKeyLong : PosEventBack;
            return r;
        case POS_INPUT_KEY_RIGHT:
            r.kind = PosKeyRouteFront;
            r.key = PosKeyRight;
            r.type = is_long ? PosEventKeyLong : PosEventKeyShort;
            return r;
        default:
            return r;
    }
}
