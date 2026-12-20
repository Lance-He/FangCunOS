/*
 * fc_mq: ring buffer + one lock + two condition waits. Implemented here rather
 * than with FreeRTOS queues so that the host tests run this exact code.
 */
#include <stdlib.h>
#include <string.h>

#include "fc_core_internal.h"
#include "fc_mq.h"
#include "fc_port.h"

struct FcMq {
    FcPortMutex* lock;
    FcCond not_empty;
    FcCond not_full;
    uint8_t* buffer;
    uint32_t capacity;
    size_t msg_size;
    uint32_t head;          ///< index of the oldest message
    uint32_t count;
    uint32_t users;         ///< threads inside put/get
    bool closing;           ///< fc_mq_free() has started
    FcPortSem* drained;    ///< given by the last user to leave while closing
};

FcMq* fc_mq_alloc(uint32_t capacity, size_t msg_size) {
    if (capacity == 0 || msg_size == 0) return NULL;
    if ((size_t)capacity > SIZE_MAX / msg_size) return NULL;

    FcMq* mq = calloc(1, sizeof(*mq));
    if (mq == NULL) return NULL;
    mq->buffer = malloc((size_t)capacity * msg_size);
    mq->lock = fc_port_mutex_create();
    mq->drained = fc_port_sem_create(1, 0);
    const bool ok_ne = fc_cond_init(&mq->not_empty);
    const bool ok_nf = fc_cond_init(&mq->not_full);
    if (mq->buffer == NULL || mq->lock == NULL || mq->drained == NULL || !ok_ne || !ok_nf) {
        fc_cond_deinit(&mq->not_full);
        fc_cond_deinit(&mq->not_empty);
        fc_port_sem_destroy(mq->drained);
        fc_port_mutex_destroy(mq->lock);
        free(mq->buffer);
        free(mq);
        return NULL;
    }
    mq->capacity = capacity;
    mq->msg_size = msg_size;
    return mq;
}

void fc_mq_free(FcMq* mq) {
    if (mq == NULL) return;
    fc_port_mutex_lock(mq->lock, FC_PORT_FOREVER);
    mq->closing = true;
    fc_cond_broadcast(&mq->not_empty);
    fc_cond_broadcast(&mq->not_full);
    const bool wait = mq->users > 0;
    fc_port_mutex_unlock(mq->lock);

    if (wait) fc_port_sem_take(mq->drained, FC_PORT_FOREVER);
    // The last user gave `drained` while holding the lock; taking the lock once
    // more makes sure it has let go before the lock is destroyed.
    fc_port_mutex_lock(mq->lock, FC_PORT_FOREVER);
    fc_port_mutex_unlock(mq->lock);

    fc_cond_deinit(&mq->not_full);
    fc_cond_deinit(&mq->not_empty);
    fc_port_sem_destroy(mq->drained);
    fc_port_mutex_destroy(mq->lock);
    free(mq->buffer);
    free(mq);
}

// Called with the lock held, on the way out of put/get.
static void leave_locked(FcMq* mq) {
    mq->users--;
    if (mq->closing && mq->users == 0) fc_port_sem_give(mq->drained);
}

FcStatus fc_mq_put(FcMq* mq, const void* msg, uint32_t timeout_ms) {
    if (mq == NULL || msg == NULL) return FcErrInvalidArg;
    const uint64_t deadline = fc_deadline_from_timeout(timeout_ms);
    FcStatus st;

    fc_port_mutex_lock(mq->lock, FC_PORT_FOREVER);
    if (mq->closing) {
        fc_port_mutex_unlock(mq->lock);
        return FcErrInvalidState;
    }
    mq->users++;
    for (;;) {
        if (mq->closing) {
            st = FcErrInvalidState;
            break;
        }
        if (mq->count < mq->capacity) {
            const uint32_t tail = (mq->head + mq->count) % mq->capacity;
            memcpy(mq->buffer + (size_t)tail * mq->msg_size, msg, mq->msg_size);
            mq->count++;
            fc_cond_signal(&mq->not_empty);
            st = FcOk;
            break;
        }
        if (fc_deadline_remaining(deadline) == 0) {
            st = FcErrTimeout;
            break;
        }
        fc_cond_wait(&mq->not_full, mq->lock, deadline);
    }
    leave_locked(mq);
    fc_port_mutex_unlock(mq->lock);
    return st;
}

FcStatus fc_mq_get(FcMq* mq, void* msg, uint32_t timeout_ms) {
    if (mq == NULL || msg == NULL) return FcErrInvalidArg;
    const uint64_t deadline = fc_deadline_from_timeout(timeout_ms);
    FcStatus st;

    fc_port_mutex_lock(mq->lock, FC_PORT_FOREVER);
    if (mq->closing) {
        fc_port_mutex_unlock(mq->lock);
        return FcErrInvalidState;
    }
    mq->users++;
    for (;;) {
        if (mq->closing) {
            st = FcErrInvalidState;
            break;
        }
        if (mq->count > 0) {
            memcpy(msg, mq->buffer + (size_t)mq->head * mq->msg_size, mq->msg_size);
            mq->head = (mq->head + 1) % mq->capacity;
            mq->count--;
            fc_cond_signal(&mq->not_full);
            st = FcOk;
            break;
        }
        if (fc_deadline_remaining(deadline) == 0) {
            st = FcErrTimeout;
            break;
        }
        fc_cond_wait(&mq->not_empty, mq->lock, deadline);
    }
    leave_locked(mq);
    fc_port_mutex_unlock(mq->lock);
    return st;
}

uint32_t fc_mq_count(FcMq* mq) {
    if (mq == NULL) return 0;
    fc_port_mutex_lock(mq->lock, FC_PORT_FOREVER);
    const uint32_t n = mq->count;
    fc_port_mutex_unlock(mq->lock);
    return n;
}

uint32_t fc_mq_space(FcMq* mq) {
    if (mq == NULL) return 0;
    fc_port_mutex_lock(mq->lock, FC_PORT_FOREVER);
    const uint32_t n = mq->capacity - mq->count;
    fc_port_mutex_unlock(mq->lock);
    return n;
}

void fc_mq_reset(FcMq* mq) {
    if (mq == NULL) return;
    fc_port_mutex_lock(mq->lock, FC_PORT_FOREVER);
    mq->head = 0;
    mq->count = 0;
    fc_cond_broadcast(&mq->not_full);
    fc_port_mutex_unlock(mq->lock);
}
