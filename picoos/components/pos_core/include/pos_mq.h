/*
 * pos_mq: fixed-size message queue, FIFO, copies messages in and out.
 * The main way services and apps talk to each other.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "pos_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PosMq PosMq;

/// capacity >= 1 messages of msg_size >= 1 bytes each.
PosMq* pos_mq_alloc(uint32_t capacity, size_t msg_size);

/// Threads blocked in put/get on this queue return PosErrInvalidState.
void pos_mq_free(PosMq* mq);

/// Blocks while full. PosErrTimeout when still full after timeout_ms (0 = do not wait).
PosStatus pos_mq_put(PosMq* mq, const void* msg, uint32_t timeout_ms);

/// Blocks while empty. PosErrTimeout when still empty after timeout_ms.
PosStatus pos_mq_get(PosMq* mq, void* msg, uint32_t timeout_ms);

uint32_t pos_mq_count(PosMq* mq);
uint32_t pos_mq_space(PosMq* mq);

/// Drop every queued message.
void pos_mq_reset(PosMq* mq);

#ifdef __cplusplus
}
#endif
