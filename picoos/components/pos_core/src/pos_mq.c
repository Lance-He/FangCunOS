/*
 * pos_mq: ring buffer + one lock + two condition waits. Implemented here rather
 * than with FreeRTOS queues so that the host tests run this exact code.
 */
#include <stdlib.h>
#include <string.h>

#include "pos_core_internal.h"
#include "pos_mq.h"
#include "pos_port.h"

struct PosMq {
    PosPortMutex* lock;
    PosCond not_empty;
    PosCond not_full;
    uint8_t* buffer;
    uint32_t capacity;
    size_t msg_size;
    uint32_t head;          ///< index of the oldest message
    uint32_t count;
    uint32_t users;         ///< threads inside put/get
    bool closing;           ///< pos_mq_free() has started
    PosPortSem* drained;    ///< given by the last user to leave while closing
};

PosMq* pos_mq_alloc(uint32_t capacity, size_t msg_size) {
    if (capacity == 0 || msg_size == 0) return NULL;
    if ((size_t)capacity > SIZE_MAX / msg_size) return NULL;

    PosMq* mq = calloc(1, sizeof(*mq));
    if (mq == NULL) return NULL;
    mq->buffer = malloc((size_t)capacity * msg_size);
    mq->lock = pos_port_mutex_create();
    mq->drained = pos_port_sem_create(1, 0);
    const bool ok_ne = pos_cond_init(&mq->not_empty);
    const bool ok_nf = pos_cond_init(&mq->not_full);
    if (mq->buffer == NULL || mq->lock == NULL || mq->drained == NULL || !ok_ne || !ok_nf) {
        pos_cond_deinit(&mq->not_full);
        pos_cond_deinit(&mq->not_empty);
        pos_port_sem_destroy(mq->drained);
        pos_port_mutex_destroy(mq->lock);
        free(mq->buffer);
        free(mq);
        return NULL;
    }
    mq->capacity = capacity;
    mq->msg_size = msg_size;
    return mq;
}

void pos_mq_free(PosMq* mq) {
    if (mq == NULL) return;
    pos_port_mutex_lock(mq->lock, POS_PORT_FOREVER);
    mq->closing = true;
    pos_cond_broadcast(&mq->not_empty);
    pos_cond_broadcast(&mq->not_full);
    const bool wait = mq->users > 0;
    pos_port_mutex_unlock(mq->lock);

    if (wait) pos_port_sem_take(mq->drained, POS_PORT_FOREVER);
    // The last user gave `drained` while holding the lock; taking the lock once
    // more makes sure it has let go before the lock is destroyed.
    pos_port_mutex_lock(mq->lock, POS_PORT_FOREVER);
    pos_port_mutex_unlock(mq->lock);

    pos_cond_deinit(&mq->not_full);
    pos_cond_deinit(&mq->not_empty);
    pos_port_sem_destroy(mq->drained);
    pos_port_mutex_destroy(mq->lock);
    free(mq->buffer);
    free(mq);
}

// Called with the lock held, on the way out of put/get.
static void leave_locked(PosMq* mq) {
    mq->users--;
    if (mq->closing && mq->users == 0) pos_port_sem_give(mq->drained);
}

PosStatus pos_mq_put(PosMq* mq, const void* msg, uint32_t timeout_ms) {
    if (mq == NULL || msg == NULL) return PosErrInvalidArg;
    const uint64_t deadline = pos_deadline_from_timeout(timeout_ms);
    PosStatus st;

    pos_port_mutex_lock(mq->lock, POS_PORT_FOREVER);
    if (mq->closing) {
        pos_port_mutex_unlock(mq->lock);
        return PosErrInvalidState;
    }
    mq->users++;
    for (;;) {
        if (mq->closing) {
            st = PosErrInvalidState;
            break;
        }
        if (mq->count < mq->capacity) {
            const uint32_t tail = (mq->head + mq->count) % mq->capacity;
            memcpy(mq->buffer + (size_t)tail * mq->msg_size, msg, mq->msg_size);
            mq->count++;
            pos_cond_signal(&mq->not_empty);
            st = PosOk;
            break;
        }
        if (pos_deadline_remaining(deadline) == 0) {
            st = PosErrTimeout;
            break;
        }
        pos_cond_wait(&mq->not_full, mq->lock, deadline);
    }
    leave_locked(mq);
    pos_port_mutex_unlock(mq->lock);
    return st;
}

PosStatus pos_mq_get(PosMq* mq, void* msg, uint32_t timeout_ms) {
    if (mq == NULL || msg == NULL) return PosErrInvalidArg;
    const uint64_t deadline = pos_deadline_from_timeout(timeout_ms);
    PosStatus st;

    pos_port_mutex_lock(mq->lock, POS_PORT_FOREVER);
    if (mq->closing) {
        pos_port_mutex_unlock(mq->lock);
        return PosErrInvalidState;
    }
    mq->users++;
    for (;;) {
        if (mq->closing) {
            st = PosErrInvalidState;
            break;
        }
        if (mq->count > 0) {
            memcpy(msg, mq->buffer + (size_t)mq->head * mq->msg_size, mq->msg_size);
            mq->head = (mq->head + 1) % mq->capacity;
            mq->count--;
            pos_cond_signal(&mq->not_full);
            st = PosOk;
            break;
        }
        if (pos_deadline_remaining(deadline) == 0) {
            st = PosErrTimeout;
            break;
        }
        pos_cond_wait(&mq->not_empty, mq->lock, deadline);
    }
    leave_locked(mq);
    pos_port_mutex_unlock(mq->lock);
    return st;
}

uint32_t pos_mq_count(PosMq* mq) {
    if (mq == NULL) return 0;
    pos_port_mutex_lock(mq->lock, POS_PORT_FOREVER);
    const uint32_t n = mq->count;
    pos_port_mutex_unlock(mq->lock);
    return n;
}

uint32_t pos_mq_space(PosMq* mq) {
    if (mq == NULL) return 0;
    pos_port_mutex_lock(mq->lock, POS_PORT_FOREVER);
    const uint32_t n = mq->capacity - mq->count;
    pos_port_mutex_unlock(mq->lock);
    return n;
}

void pos_mq_reset(PosMq* mq) {
    if (mq == NULL) return;
    pos_port_mutex_lock(mq->lock, POS_PORT_FOREVER);
    mq->head = 0;
    mq->count = 0;
    pos_cond_broadcast(&mq->not_full);
    pos_port_mutex_unlock(mq->lock);
}
