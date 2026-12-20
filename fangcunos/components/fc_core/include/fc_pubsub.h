/*
 * fc_pubsub: synchronous publish / subscribe, for input, power and card events.
 * Callbacks run in the publisher's thread, in subscription order. They must be
 * short and must not block; forward to a fc_mq for real work.
 */
#pragma once

#include "fc_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FcPubSub FcPubSub;
typedef struct FcSubscription FcSubscription;

typedef void (*FcPubSubCallback)(const void* message, void* ctx);

FcPubSub* fc_pubsub_alloc(void);

/// Frees the remaining subscriptions too.
void fc_pubsub_free(FcPubSub* pubsub);

/// NULL when out of memory.
FcSubscription* fc_pubsub_subscribe(FcPubSub* pubsub, FcPubSubCallback callback, void* ctx);

/// After this returns the callback is not running and will not run again.
/// Calling it from inside that same callback is allowed.
void fc_pubsub_unsubscribe(FcPubSub* pubsub, FcSubscription* subscription);

/// Calls every subscriber. A callback may subscribe or unsubscribe (itself or
/// others) while a publish is in progress; a subscription added during a publish
/// first sees the next message.
void fc_pubsub_publish(FcPubSub* pubsub, const void* message);

#ifdef __cplusplus
}
#endif
