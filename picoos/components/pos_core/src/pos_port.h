/*
 * pos_port: the port layer under pos_core. Private to the component.
 *
 * Everything in pos_core except the two back ends is written against this header
 * and the C standard library only, so the host unit tests exercise the same code
 * that runs on the device:
 *
 *   port_freertos.c  FreeRTOS + ESP-IDF (device)
 *   port_host.c      pthreads (host tests, built with POS_HOST=1)
 *
 * The set is deliberately small: recursive mutex, counting semaphore with timeout,
 * thread creation, current-thread id, monotonic clock, sleep, console output,
 * a little memory retained across a software reset, restart, and a one-time init
 * helper. Queues, timers, condition waits etc. are built on top in portable code.
 *
 * Timeouts are milliseconds; POS_PORT_FOREVER waits without limit, 0 does not
 * wait at all.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POS_PORT_FOREVER 0xFFFFFFFFu

// ---------------------------------------------------------------------------
// Recursive mutex. Priority inheritance on the device.
// ---------------------------------------------------------------------------

typedef struct PosPortMutex PosPortMutex;

/// NULL when out of memory.
PosPortMutex* pos_port_mutex_create(void);
void pos_port_mutex_destroy(PosPortMutex* mutex);
/// True when acquired (again, for the owner) within timeout_ms.
bool pos_port_mutex_lock(PosPortMutex* mutex, uint32_t timeout_ms);
/// False when the calling thread does not hold the mutex.
bool pos_port_mutex_unlock(PosPortMutex* mutex);

// ---------------------------------------------------------------------------
// Counting semaphore.
// ---------------------------------------------------------------------------

typedef struct PosPortSem PosPortSem;

/// 1 <= max_count, initial_count <= max_count. NULL when out of memory.
PosPortSem* pos_port_sem_create(uint32_t max_count, uint32_t initial_count);
void pos_port_sem_destroy(PosPortSem* sem);
/// True when a count was taken within timeout_ms.
bool pos_port_sem_take(PosPortSem* sem, uint32_t timeout_ms);
/// False (and no change) when the count is already at max_count.
bool pos_port_sem_give(PosPortSem* sem);
uint32_t pos_port_sem_count(PosPortSem* sem);

// ---------------------------------------------------------------------------
// Threads.
// ---------------------------------------------------------------------------

typedef void (*PosPortThreadEntry)(void* arg);

typedef struct {
    const char* name;     ///< at most 15 characters are used
    uint32_t stack_size;  ///< bytes, > 0. Ignored on the host.
    int priority;         ///< PosPriority value (pos_thread.h). Ignored on the host.
    int core;             ///< 0, 1 or -1 for any. Ignored on the host.
} PosPortThreadConfig;

/// Create and start a native thread running entry(arg). When entry returns the
/// native thread ends and releases its own resources; nothing has to join it.
/// Exit notification is the caller's business (pos_thread does it with a
/// semaphore given as the last step of entry). False when out of resources.
bool pos_port_thread_create(const PosPortThreadConfig* config, PosPortThreadEntry entry, void* arg);

/// Identifier of the calling thread, never 0, unique among living threads.
uintptr_t pos_port_thread_id(void);

/// Name the native scheduler knows the calling thread by; "" when it has none.
const char* pos_port_thread_native_name(void);

// ---------------------------------------------------------------------------
// Time.
// ---------------------------------------------------------------------------

/// Monotonic milliseconds. 64 bits so that internal deadlines never wrap; the
/// public pos_tick_ms() is the low 32 bits of this value.
uint64_t pos_port_time_ms(void);

/// Sleep at least ms milliseconds (0 yields).
void pos_port_sleep_ms(uint32_t ms);

// ---------------------------------------------------------------------------
// Console.
// ---------------------------------------------------------------------------

/// Write one finished log line (no trailing newline). level is a PosLogLevel.
void pos_port_log_line(int level, const char* tag, const char* line);

// ---------------------------------------------------------------------------
// Memory retained across a software reset (pos_check).
// ---------------------------------------------------------------------------

#define POS_PORT_RETAINED_MAX 128u

/// Store size <= POS_PORT_RETAINED_MAX bytes, replacing what was there.
void pos_port_retained_store(const void* data, size_t size);
/// True and copies the stored bytes when a valid record of exactly `size` bytes
/// is present (magic and checksum checked on the device).
bool pos_port_retained_load(void* data, size_t size);
void pos_port_retained_clear(void);

/// Restart the system. On the host this calls the restart hook, then abort().
void pos_port_restart(void) __attribute__((noreturn));

// ---------------------------------------------------------------------------
// One-time initialisation, safe against concurrent first use.
// ---------------------------------------------------------------------------

typedef struct {
    volatile int state;   ///< 0 not done, 1 running, 2 done. Zero-initialise.
} PosPortOnce;

#define POS_PORT_ONCE_INIT { 0 }

/// Runs init once. When init returns false the next call tries again. Returns
/// true when initialisation has completed successfully.
bool pos_port_once(PosPortOnce* once, bool (*init)(void));

#if defined(POS_HOST) && POS_HOST
// ---------------------------------------------------------------------------
// Host-only test hooks.
// ---------------------------------------------------------------------------

/// Called by pos_port_restart() instead of restarting. A test hook normally
/// longjmp()s back into the test; when it returns, the process aborts.
/// NULL restores the default (abort at once).
void pos_port_host_set_restart_hook(void (*hook)(void));

/// Move the clock forward so that the low 32 bits of pos_port_time_ms() equal
/// `low32` (the clock never goes backwards). Used to test wrap-around.
void pos_port_host_advance_clock_to(uint32_t low32);
#endif

#ifdef __cplusplus
}
#endif
