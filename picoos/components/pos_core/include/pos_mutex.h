/*
 * pos_mutex / pos_semaphore.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pos_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PosMutex PosMutex;
typedef struct PosSemaphore PosSemaphore;

/// Recursive mutex with priority inheritance on the device.
PosMutex* pos_mutex_alloc(void);
void pos_mutex_free(PosMutex* mutex);
/// PosOk, or PosErrTimeout.
PosStatus pos_mutex_acquire(PosMutex* mutex, uint32_t timeout_ms);
/// PosErrInvalidState when the caller does not hold it.
PosStatus pos_mutex_release(PosMutex* mutex);

/// Counting semaphore. initial_count <= max_count, max_count >= 1.
PosSemaphore* pos_semaphore_alloc(uint32_t max_count, uint32_t initial_count);
void pos_semaphore_free(PosSemaphore* semaphore);
PosStatus pos_semaphore_acquire(PosSemaphore* semaphore, uint32_t timeout_ms);
/// PosErrInvalidState when already at max_count.
PosStatus pos_semaphore_release(PosSemaphore* semaphore);
uint32_t pos_semaphore_count(PosSemaphore* semaphore);

#ifdef __cplusplus
}
#endif
