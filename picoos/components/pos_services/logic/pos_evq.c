/*
 * pos_evq: bounded event queue, see pos_evq.h.
 */
#include "pos_evq.h"

#include <stddef.h>
#include <string.h>

void pos_evq_init(PosEvq* q) {
    if (q == NULL) return;
    memset(q, 0, sizeof(*q));
}

static int slot(const PosEvq* q, int i) { return (q->head + i) % POS_EVQ_CAPACITY; }

// Remove the i-th oldest item, keeping the order of the rest.
static void remove_at(PosEvq* q, int i) {
    for (int k = i; k < q->count - 1; k++) q->items[slot(q, k)] = q->items[slot(q, k + 1)];
    q->count--;
}

bool pos_evq_push(PosEvq* q, const PosEvent* ev) {
    if (q == NULL || ev == NULL) return false;
    if (q->count == POS_EVQ_CAPACITY) {
        int oldest_move = -1;
        for (int i = 0; i < q->count; i++) {
            if (q->items[slot(q, i)].type == PosEventTouchMove) {
                oldest_move = i;
                break;
            }
        }
        if (oldest_move >= 0) {
            remove_at(q, oldest_move);
            q->dropped_moves++;
        } else if (ev->type == PosEventTouchMove) {
            q->dropped_moves++;
            return false;
        } else {
            q->refused++;
            return false;
        }
    }
    q->items[slot(q, q->count)] = *ev;
    q->count++;
    return true;
}

bool pos_evq_pop(PosEvq* q, PosEvent* out) {
    if (q == NULL || q->count == 0) return false;
    if (out != NULL) *out = q->items[q->head];
    q->head = (uint16_t)((q->head + 1) % POS_EVQ_CAPACITY);
    q->count--;
    return true;
}

int pos_evq_count(const PosEvq* q) { return q != NULL ? q->count : 0; }
