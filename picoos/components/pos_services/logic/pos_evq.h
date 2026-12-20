/*
 * pos_evq: the bounded event queue of the app and of the desktop (M2 spec §6.2).
 *
 * Pure logic, no locking (the caller holds its own lock). Host-tested.
 *
 * Policy when full: the oldest queued TouchMove is dropped to make room; a new
 * TouchMove is dropped if no older one can go. Downs, ups, keys and system events
 * are never dropped in favour of anything; only when the queue is full of them
 * (the reader has stopped) is a new one refused, and counted. PosEventExit does
 * not go through this queue at all: the loader keeps it as a flag that the reader
 * sees first, so it can never be lost.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pos_api.h"

#ifdef __cplusplus
extern "C" {
#endif

#define POS_EVQ_CAPACITY 32

typedef struct {
    PosEvent items[POS_EVQ_CAPACITY];
    uint16_t head;              ///< index of the oldest item
    uint16_t count;
    uint32_t dropped_moves;
    uint32_t refused;           ///< non-move events refused because the queue was full of them
} PosEvq;

void pos_evq_init(PosEvq* q);
/// False if `ev` itself was not queued (a dropped move, or a refusal).
bool pos_evq_push(PosEvq* q, const PosEvent* ev);
bool pos_evq_pop(PosEvq* q, PosEvent* out);
int pos_evq_count(const PosEvq* q);

#ifdef __cplusplus
}
#endif
