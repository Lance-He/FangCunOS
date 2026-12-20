/*
 * fc_mutex / fc_semaphore.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fc_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FcMutex FcMutex;
typedef struct FcSemaphore FcSemaphore;

/// Recursive mutex with priority inheritance on the device.
FcMutex* fc_mutex_alloc(void);
void fc_mutex_free(FcMutex* mutex);
/// FcOk, or FcErrTimeout.
FcStatus fc_mutex_acquire(FcMutex* mutex, uint32_t timeout_ms);
/// FcErrInvalidState when the caller does not hold it.
FcStatus fc_mutex_release(FcMutex* mutex);

/// Counting semaphore. initial_count <= max_count, max_count >= 1.
FcSemaphore* fc_semaphore_alloc(uint32_t max_count, uint32_t initial_count);
void fc_semaphore_free(FcSemaphore* semaphore);
FcStatus fc_semaphore_acquire(FcSemaphore* semaphore, uint32_t timeout_ms);
/// FcErrInvalidState when already at max_count.
FcStatus fc_semaphore_release(FcSemaphore* semaphore);
uint32_t fc_semaphore_count(FcSemaphore* semaphore);

#ifdef __cplusplus
}
#endif
