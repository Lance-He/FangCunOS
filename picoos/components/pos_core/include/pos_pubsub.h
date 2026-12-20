/*
 * pos_pubsub: synchronous publish / subscribe, for input, power and card events.
 * Callbacks run in the publisher's thread, in subscription order. They must be
 * short and must not block; forward to a pos_mq for real work.
 */
#pragma once

#include "pos_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PosPubSub PosPubSub;
typedef struct PosSubscription PosSubscription;

typedef void (*PosPubSubCallback)(const void* message, void* ctx);

PosPubSub* pos_pubsub_alloc(void);

/// Frees the remaining subscriptions too.
void pos_pubsub_free(PosPubSub* pubsub);

/// NULL when out of memory.
PosSubscription* pos_pubsub_subscribe(PosPubSub* pubsub, PosPubSubCallback callback, void* ctx);

/// After this returns the callback is not running and will not run again.
/// Calling it from inside that same callback is allowed.
void pos_pubsub_unsubscribe(PosPubSub* pubsub, PosSubscription* subscription);

/// Calls every subscriber. A callback may subscribe or unsubscribe (itself or
/// others) while a publish is in progress; a subscription added during a publish
/// first sees the next message.
void pos_pubsub_publish(PosPubSub* pubsub, const void* message);

#ifdef __cplusplus
}
#endif
