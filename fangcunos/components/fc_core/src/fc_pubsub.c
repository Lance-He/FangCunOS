/*
 * fc_pubsub: synchronous publish / subscribe.
 *
 * One recursive lock per pubsub, held for the whole of a publish. That gives the
 * header's guarantees directly:
 *   - another thread's fc_pubsub_unsubscribe() waits for a publish in progress,
 *     so once it returns the callback is not running and will not run again;
 *   - a callback runs in the publishing thread, which already holds the lock, so
 *     it may subscribe or unsubscribe (itself or others) without deadlocking.
 * During a publish, removed nodes are only marked and are unlinked when the
 * outermost publish ends; nodes added during a publish carry a sequence number
 * at or above the publish's limit and are skipped until the next message.
 * Cost: concurrent publishes on one pubsub run one after the other, and a
 * callback that blocks on a thread waiting for this lock deadlocks (callbacks
 * must not block, see fc_pubsub.h).
 */
#include <stdbool.h>
#include <stdlib.h>

#include "fc_port.h"
#include "fc_pubsub.h"

struct FcSubscription {
    FcSubscription* next;
    FcPubSubCallback callback;
    void* ctx;
    uint64_t seq;
    bool removed;
};

struct FcPubSub {
    FcPortMutex* lock;
    FcSubscription* head;
    FcSubscription* tail;
    uint64_t next_seq;
    uint32_t publish_depth;   ///< nested publishes in the thread holding the lock
    bool has_removed;         ///< some nodes are marked removed and still linked
};

FcPubSub* fc_pubsub_alloc(void) {
    FcPubSub* ps = calloc(1, sizeof(*ps));
    if (ps == NULL) return NULL;
    ps->lock = fc_port_mutex_create();
    if (ps->lock == NULL) {
        free(ps);
        return NULL;
    }
    return ps;
}

void fc_pubsub_free(FcPubSub* ps) {
    if (ps == NULL) return;
    fc_port_mutex_lock(ps->lock, FC_PORT_FOREVER);
    FcSubscription* s = ps->head;
    while (s != NULL) {
        FcSubscription* next = s->next;
        free(s);
        s = next;
    }
    ps->head = ps->tail = NULL;
    fc_port_mutex_unlock(ps->lock);
    fc_port_mutex_destroy(ps->lock);
    free(ps);
}

FcSubscription* fc_pubsub_subscribe(FcPubSub* ps, FcPubSubCallback callback, void* ctx) {
    if (ps == NULL || callback == NULL) return NULL;
    FcSubscription* s = calloc(1, sizeof(*s));
    if (s == NULL) return NULL;
    s->callback = callback;
    s->ctx = ctx;

    fc_port_mutex_lock(ps->lock, FC_PORT_FOREVER);
    s->seq = ps->next_seq++;
    if (ps->tail != NULL) {
        ps->tail->next = s;
    } else {
        ps->head = s;
    }
    ps->tail = s;
    fc_port_mutex_unlock(ps->lock);
    return s;
}

static void unlink_locked(FcPubSub* ps, FcSubscription* s, FcSubscription* prev) {
    if (prev != NULL) {
        prev->next = s->next;
    } else {
        ps->head = s->next;
    }
    if (ps->tail == s) ps->tail = prev;
    free(s);
}

static void sweep_locked(FcPubSub* ps) {
    FcSubscription* prev = NULL;
    FcSubscription* s = ps->head;
    while (s != NULL) {
        FcSubscription* next = s->next;
        if (s->removed) {
            unlink_locked(ps, s, prev);
        } else {
            prev = s;
        }
        s = next;
    }
    ps->has_removed = false;
}

void fc_pubsub_unsubscribe(FcPubSub* ps, FcSubscription* subscription) {
    if (ps == NULL || subscription == NULL) return;
    fc_port_mutex_lock(ps->lock, FC_PORT_FOREVER);
    FcSubscription* prev = NULL;
    for (FcSubscription* s = ps->head; s != NULL; prev = s, s = s->next) {
        if (s != subscription) continue;
        if (!s->removed) {
            if (ps->publish_depth > 0) {
                // A publish in this thread may be iterating over this node.
                s->removed = true;
                ps->has_removed = true;
            } else {
                unlink_locked(ps, s, prev);
            }
        }
        break;
    }
    fc_port_mutex_unlock(ps->lock);
}

void fc_pubsub_publish(FcPubSub* ps, const void* message) {
    if (ps == NULL) return;
    fc_port_mutex_lock(ps->lock, FC_PORT_FOREVER);
    ps->publish_depth++;
    const uint64_t limit = ps->next_seq;
    for (FcSubscription* s = ps->head; s != NULL; s = s->next) {
        if (s->removed || s->seq >= limit) continue;
        s->callback(message, s->ctx);
    }
    if (--ps->publish_depth == 0 && ps->has_removed) sweep_locked(ps);
    fc_port_mutex_unlock(ps->lock);
}
