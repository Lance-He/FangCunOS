/*
 * fc_mutex / fc_semaphore: thin wrappers over the port primitives. The public
 * handles are the port objects themselves.
 */
#include <stddef.h>

#include "fc_mutex.h"
#include "fc_port.h"

FcMutex* fc_mutex_alloc(void) {
    return (FcMutex*)fc_port_mutex_create();
}

void fc_mutex_free(FcMutex* mutex) {
    fc_port_mutex_destroy((FcPortMutex*)mutex);
}

FcStatus fc_mutex_acquire(FcMutex* mutex, uint32_t timeout_ms) {
    if (mutex == NULL) return FcErrInvalidArg;
    return fc_port_mutex_lock((FcPortMutex*)mutex, timeout_ms) ? FcOk : FcErrTimeout;
}

FcStatus fc_mutex_release(FcMutex* mutex) {
    if (mutex == NULL) return FcErrInvalidArg;
    return fc_port_mutex_unlock((FcPortMutex*)mutex) ? FcOk : FcErrInvalidState;
}

FcSemaphore* fc_semaphore_alloc(uint32_t max_count, uint32_t initial_count) {
    if (max_count == 0 || initial_count > max_count) return NULL;
    return (FcSemaphore*)fc_port_sem_create(max_count, initial_count);
}

void fc_semaphore_free(FcSemaphore* semaphore) {
    fc_port_sem_destroy((FcPortSem*)semaphore);
}

FcStatus fc_semaphore_acquire(FcSemaphore* semaphore, uint32_t timeout_ms) {
    if (semaphore == NULL) return FcErrInvalidArg;
    return fc_port_sem_take((FcPortSem*)semaphore, timeout_ms) ? FcOk : FcErrTimeout;
}

FcStatus fc_semaphore_release(FcSemaphore* semaphore) {
    if (semaphore == NULL) return FcErrInvalidArg;
    return fc_port_sem_give((FcPortSem*)semaphore) ? FcOk : FcErrInvalidState;
}

uint32_t fc_semaphore_count(FcSemaphore* semaphore) {
    if (semaphore == NULL) return 0;
    return fc_port_sem_count((FcPortSem*)semaphore);
}
