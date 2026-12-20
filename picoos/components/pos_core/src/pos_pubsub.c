/*
 * pos_pubsub: synchronous publish / subscribe.
 *
 * One recursive lock per pubsub, held for the whole of a publish. That gives the
 * header's guarantees directly:
 *   - another thread's pos_pubsub_unsubscribe() waits for a publish in progress,
 *     so once it returns the callback is not running and will not run again;
 *   - a callback runs in the publishing thread, which already holds the lock, so
 *     it may subscribe or unsubscribe (itself or others) without deadlocking.
 * During a publish, removed nodes are only marked and are unlinked when the
 * outermost publish ends; nodes added during a publish carry a sequence number
 * at or above the publish's limit and are skipped until the next message.
 * Cost: concurrent publishes on one pubsub run one after the other, and a
 * callback that blocks on a thread waiting for this lock deadlocks (callbacks
 * must not block, see pos_pubsub.h).
 */
#include <stdbool.h>
#include <stdlib.h>

#include "pos_port.h"
#include "pos_pubsub.h"

struct PosSubscription {
    PosSubscription* next;
    PosPubSubCallback callback;
    void* ctx;
    uint64_t seq;
    bool removed;
};

struct PosPubSub {
    PosPortMutex* lock;
    PosSubscription* head;
    PosSubscription* tail;
    uint64_t next_seq;
    uint32_t publish_depth;   ///< nested publishes in the thread holding the lock
    bool has_removed;         ///< some nodes are marked removed and still linked
};

PosPubSub* pos_pubsub_alloc(void) {
    PosPubSub* ps = calloc(1, sizeof(*ps));
    if (ps == NULL) return NULL;
    ps->lock = pos_port_mutex_create();
    if (ps->lock == NULL) {
        free(ps);
        return NULL;
    }
    return ps;
}

void pos_pubsub_free(PosPubSub* ps) {
    if (ps == NULL) return;
    pos_port_mutex_lock(ps->lock, POS_PORT_FOREVER);
    PosSubscription* s = ps->head;
    while (s != NULL) {
        PosSubscription* next = s->next;
        free(s);
        s = next;
    }
    ps->head = ps->tail = NULL;
    pos_port_mutex_unlock(ps->lock);
    pos_port_mutex_destroy(ps->lock);
    free(ps);
}

PosSubscription* pos_pubsub_subscribe(PosPubSub* ps, PosPubSubCallback callback, void* ctx) {
    if (ps == NULL || callback == NULL) return NULL;
    PosSubscription* s = calloc(1, sizeof(*s));
    if (s == NULL) return NULL;
    s->callback = callback;
    s->ctx = ctx;

    pos_port_mutex_lock(ps->lock, POS_PORT_FOREVER);
    s->seq = ps->next_seq++;
    if (ps->tail != NULL) {
        ps->tail->next = s;
    } else {
        ps->head = s;
    }
    ps->tail = s;
    pos_port_mutex_unlock(ps->lock);
    return s;
}

static void unlink_locked(PosPubSub* ps, PosSubscription* s, PosSubscription* prev) {
    if (prev != NULL) {
        prev->next = s->next;
    } else {
        ps->head = s->next;
    }
    if (ps->tail == s) ps->tail = prev;
    free(s);
}

static void sweep_locked(PosPubSub* ps) {
    PosSubscription* prev = NULL;
    PosSubscription* s = ps->head;
    while (s != NULL) {
        PosSubscription* next = s->next;
        if (s->removed) {
            unlink_locked(ps, s, prev);
        } else {
            prev = s;
        }
        s = next;
    }
    ps->has_removed = false;
}

void pos_pubsub_unsubscribe(PosPubSub* ps, PosSubscription* subscription) {
    if (ps == NULL || subscription == NULL) return;
    pos_port_mutex_lock(ps->lock, POS_PORT_FOREVER);
    PosSubscription* prev = NULL;
    for (PosSubscription* s = ps->head; s != NULL; prev = s, s = s->next) {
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
    pos_port_mutex_unlock(ps->lock);
}

void pos_pubsub_publish(PosPubSub* ps, const void* message) {
    if (ps == NULL) return;
    pos_port_mutex_lock(ps->lock, POS_PORT_FOREVER);
    ps->publish_depth++;
    const uint64_t limit = ps->next_seq;
    for (PosSubscription* s = ps->head; s != NULL; s = s->next) {
        if (s->removed || s->seq >= limit) continue;
        s->callback(message, s->ctx);
    }
    if (--ps->publish_depth == 0 && ps->has_removed) sweep_locked(ps);
    pos_port_mutex_unlock(ps->lock);
}
