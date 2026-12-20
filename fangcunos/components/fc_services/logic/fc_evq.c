/*
 * fc_evq: bounded event queue, see fc_evq.h.
 */
#include "fc_evq.h"

#include <stddef.h>
#include <string.h>

void fc_evq_init(FcEvq* q) {
    if (q == NULL) return;
    memset(q, 0, sizeof(*q));
}

static int slot(const FcEvq* q, int i) { return (q->head + i) % FC_EVQ_CAPACITY; }

// Remove the i-th oldest item, keeping the order of the rest.
static void remove_at(FcEvq* q, int i) {
    for (int k = i; k < q->count - 1; k++) q->items[slot(q, k)] = q->items[slot(q, k + 1)];
    q->count--;
}

bool fc_evq_push(FcEvq* q, const FcEvent* ev) {
    if (q == NULL || ev == NULL) return false;
    if (q->count == FC_EVQ_CAPACITY) {
        int oldest_move = -1;
        for (int i = 0; i < q->count; i++) {
            if (q->items[slot(q, i)].type == FcEventTouchMove) {
                oldest_move = i;
                break;
            }
        }
        if (oldest_move >= 0) {
            remove_at(q, oldest_move);
            q->dropped_moves++;
        } else if (ev->type == FcEventTouchMove) {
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

bool fc_evq_pop(FcEvq* q, FcEvent* out) {
    if (q == NULL || q->count == 0) return false;
    if (out != NULL) *out = q->items[q->head];
    q->head = (uint16_t)((q->head + 1) % FC_EVQ_CAPACITY);
    q->count--;
    return true;
}

int fc_evq_count(const FcEvq* q) { return q != NULL ? q->count : 0; }
