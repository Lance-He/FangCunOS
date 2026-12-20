/*
 * pos_mutex / pos_semaphore: thin wrappers over the port primitives. The public
 * handles are the port objects themselves.
 */
#include <stddef.h>

#include "pos_mutex.h"
#include "pos_port.h"

PosMutex* pos_mutex_alloc(void) {
    return (PosMutex*)pos_port_mutex_create();
}

void pos_mutex_free(PosMutex* mutex) {
    pos_port_mutex_destroy((PosPortMutex*)mutex);
}

PosStatus pos_mutex_acquire(PosMutex* mutex, uint32_t timeout_ms) {
    if (mutex == NULL) return PosErrInvalidArg;
    return pos_port_mutex_lock((PosPortMutex*)mutex, timeout_ms) ? PosOk : PosErrTimeout;
}

PosStatus pos_mutex_release(PosMutex* mutex) {
    if (mutex == NULL) return PosErrInvalidArg;
    return pos_port_mutex_unlock((PosPortMutex*)mutex) ? PosOk : PosErrInvalidState;
}

PosSemaphore* pos_semaphore_alloc(uint32_t max_count, uint32_t initial_count) {
    if (max_count == 0 || initial_count > max_count) return NULL;
    return (PosSemaphore*)pos_port_sem_create(max_count, initial_count);
}

void pos_semaphore_free(PosSemaphore* semaphore) {
    pos_port_sem_destroy((PosPortSem*)semaphore);
}

PosStatus pos_semaphore_acquire(PosSemaphore* semaphore, uint32_t timeout_ms) {
    if (semaphore == NULL) return PosErrInvalidArg;
    return pos_port_sem_take((PosPortSem*)semaphore, timeout_ms) ? PosOk : PosErrTimeout;
}

PosStatus pos_semaphore_release(PosSemaphore* semaphore) {
    if (semaphore == NULL) return PosErrInvalidArg;
    return pos_port_sem_give((PosPortSem*)semaphore) ? PosOk : PosErrInvalidState;
}

uint32_t pos_semaphore_count(PosSemaphore* semaphore) {
    if (semaphore == NULL) return 0;
    return pos_port_sem_count((PosPortSem*)semaphore);
}
