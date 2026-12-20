/*
 * fc_mq: fixed-size message queue, FIFO, copies messages in and out.
 * The main way services and apps talk to each other.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "fc_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FcMq FcMq;

/// capacity >= 1 messages of msg_size >= 1 bytes each.
FcMq* fc_mq_alloc(uint32_t capacity, size_t msg_size);

/// Threads blocked in put/get on this queue return FcErrInvalidState.
void fc_mq_free(FcMq* mq);

/// Blocks while full. FcErrTimeout when still full after timeout_ms (0 = do not wait).
FcStatus fc_mq_put(FcMq* mq, const void* msg, uint32_t timeout_ms);

/// Blocks while empty. FcErrTimeout when still empty after timeout_ms.
FcStatus fc_mq_get(FcMq* mq, void* msg, uint32_t timeout_ms);

uint32_t fc_mq_count(FcMq* mq);
uint32_t fc_mq_space(FcMq* mq);

/// Drop every queued message.
void fc_mq_reset(FcMq* mq);

#ifdef __cplusplus
}
#endif
