/*
 * pos_port device back end: FreeRTOS + ESP-IDF.
 *
 * This is the only file of pos_core that may include ESP-IDF or FreeRTOS headers
 * (M1 spec, rule 15). Queues, timers and every other primitive are built in
 * portable code on top of the handful of functions here.
 */
#include <stdlib.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "pos_port.h"
#include "pos_thread.h"

// ---------------------------------------------------------------------------
// Priority map
//
// PosPriority        FreeRTOS   For comparison (ESP-IDF v6.1 / vendored drivers)
// -----------------  --------   ---------------------------------------------------
//                       0       FreeRTOS idle tasks
// PosPriorityIdle       1       app_main task (ESP_TASK_MAIN_PRIO = 1)
// PosPriorityLow        3       read_pico buzzer score task "bz_job" = 4
// PosPriorityNormal     5       read_pico SD probe task "sd_probe" = 5
// PosPriorityHigh       8
// PosPriorityHighest   12       lwIP tcpip 18, esp_timer task 22 (MAX - 3),
//                               epdiy feeder tasks "epd_prep" = configMAX_PRIORITIES - 1 = 24,
//                               IPC tasks 24
//
// The highest PicoOS level stays well below the panel driver's feeder tasks, so
// no PicoOS thread can delay a panel scan, and below the esp_timer task.
// ---------------------------------------------------------------------------

static const UBaseType_t k_priority_map[] = {
    [PosPriorityIdle] = 1,
    [PosPriorityLow] = 3,
    [PosPriorityNormal] = 5,
    [PosPriorityHigh] = 8,
    [PosPriorityHighest] = 12,
};

_Static_assert(sizeof(k_priority_map) / sizeof(k_priority_map[0]) == PosPriorityHighest + 1,
               "every PosPriority needs a FreeRTOS priority");
_Static_assert(12 < configMAX_PRIORITIES - 1, "PosPriorityHighest must stay below the epdiy feeder tasks");

// ---------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------

// Milliseconds to ticks, rounded up, plus one tick so that a wait never ends
// before `ms` has passed (the first tick may be partial).
static TickType_t ticks_for(uint32_t ms) {
    if (ms == POS_PORT_FOREVER) return portMAX_DELAY;
    if (ms == 0) return 0;
    uint64_t ticks = ((uint64_t)ms * (uint64_t)configTICK_RATE_HZ + 999u) / 1000u + 1u;
    if (ticks >= (uint64_t)portMAX_DELAY) ticks = (uint64_t)portMAX_DELAY - 1u;
    return (TickType_t)ticks;
}

uint64_t pos_port_time_ms(void) {
    return (uint64_t)(esp_timer_get_time() / 1000);
}

void pos_port_sleep_ms(uint32_t ms) {
    if (ms == 0) {
        taskYIELD();
        return;
    }
    // vTaskDelay never blocks forever for a finite count; split very long sleeps.
    while (ms > 0) {
        uint32_t chunk = ms > 0x7FFFFFFFu ? 0x7FFFFFFFu : ms;
        vTaskDelay(ticks_for(chunk));
        ms -= chunk;
    }
}

// ---------------------------------------------------------------------------
// Recursive mutex: FreeRTOS recursive mutexes have priority inheritance and
// refuse a give from a task that does not hold them.
// ---------------------------------------------------------------------------

PosPortMutex* pos_port_mutex_create(void) {
    return (PosPortMutex*)xSemaphoreCreateRecursiveMutex();
}

void pos_port_mutex_destroy(PosPortMutex* mutex) {
    if (mutex != NULL) vSemaphoreDelete((SemaphoreHandle_t)mutex);
}

bool pos_port_mutex_lock(PosPortMutex* mutex, uint32_t timeout_ms) {
    return xSemaphoreTakeRecursive((SemaphoreHandle_t)mutex, ticks_for(timeout_ms)) == pdTRUE;
}

bool pos_port_mutex_unlock(PosPortMutex* mutex) {
    return xSemaphoreGiveRecursive((SemaphoreHandle_t)mutex) == pdTRUE;
}

// ---------------------------------------------------------------------------
// Counting semaphore
// ---------------------------------------------------------------------------

PosPortSem* pos_port_sem_create(uint32_t max_count, uint32_t initial_count) {
    if (max_count == 0 || initial_count > max_count) return NULL;
    return (PosPortSem*)xSemaphoreCreateCounting((UBaseType_t)max_count, (UBaseType_t)initial_count);
}

void pos_port_sem_destroy(PosPortSem* sem) {
    if (sem != NULL) vSemaphoreDelete((SemaphoreHandle_t)sem);
}

bool pos_port_sem_take(PosPortSem* sem, uint32_t timeout_ms) {
    return xSemaphoreTake((SemaphoreHandle_t)sem, ticks_for(timeout_ms)) == pdTRUE;
}

bool pos_port_sem_give(PosPortSem* sem) {
    return xSemaphoreGive((SemaphoreHandle_t)sem) == pdTRUE;
}

uint32_t pos_port_sem_count(PosPortSem* sem) {
    return (uint32_t)uxSemaphoreGetCount((SemaphoreHandle_t)sem);
}

// ---------------------------------------------------------------------------
// Threads
// ---------------------------------------------------------------------------

typedef struct {
    PosPortThreadEntry entry;
    void* arg;
} TaskStart;

static void task_main(void* p) {
    TaskStart start = *(TaskStart*)p;
    free(p);
    start.entry(start.arg);
    vTaskDelete(NULL);  // the idle task frees the TCB and the stack
}

bool pos_port_thread_create(const PosPortThreadConfig* config, PosPortThreadEntry entry, void* arg) {
    if (config == NULL || entry == NULL || config->stack_size == 0) return false;
    if (config->priority < (int)PosPriorityIdle || config->priority > (int)PosPriorityHighest) return false;
    if (config->core < -1 || config->core >= portNUM_PROCESSORS) return false;

    TaskStart* start = malloc(sizeof(*start));
    if (start == NULL) return false;
    start->entry = entry;
    start->arg = arg;

    const BaseType_t core = config->core < 0 ? tskNO_AFFINITY : (BaseType_t)config->core;
    // ESP-IDF FreeRTOS takes the stack depth in bytes and copies the name.
    BaseType_t ok = xTaskCreatePinnedToCore(task_main, config->name != NULL ? config->name : "pos",
                                            config->stack_size, start,
                                            k_priority_map[config->priority], NULL, core);
    if (ok != pdPASS) {
        free(start);
        return false;
    }
    return true;
}

uintptr_t pos_port_thread_id(void) {
    return (uintptr_t)xTaskGetCurrentTaskHandle();
}

const char* pos_port_thread_native_name(void) {
    const char* name = pcTaskGetName(NULL);
    return name != NULL ? name : "";
}

// ---------------------------------------------------------------------------
// Console
// ---------------------------------------------------------------------------

void pos_port_log_line(int level, const char* tag, const char* line) {
    // pos_log has already filtered by its own level. Debug lines are passed as
    // info so that the default ESP-IDF tag level does not drop them a second time.
    esp_log_level_t esp_level = ESP_LOG_INFO;
    if (level == 0) esp_level = ESP_LOG_ERROR;
    else if (level == 1) esp_level = ESP_LOG_WARN;
    esp_log_write(esp_level, tag, "%s\n", line);
}

// ---------------------------------------------------------------------------
// Retained memory: RTC slow memory that is not initialised at boot, so it keeps
// its contents across esp_restart() and panic resets (not across power loss).
// ---------------------------------------------------------------------------

#define RETAINED_MAGIC 0x504F5343u  // "POSC"

typedef struct {
    uint32_t magic;
    uint32_t size;
    uint32_t check;
    uint8_t data[POS_PORT_RETAINED_MAX];
} Retained;

static RTC_NOINIT_ATTR Retained s_retained;

// FNV-1a over the size and the payload.
static uint32_t retained_check(uint32_t size, const uint8_t* data) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < 4; i++) {
        h ^= (size >> (8 * i)) & 0xFFu;
        h *= 16777619u;
    }
    for (uint32_t i = 0; i < size; i++) {
        h ^= data[i];
        h *= 16777619u;
    }
    return h;
}

void pos_port_retained_store(const void* data, size_t size) {
    if (data == NULL || size > POS_PORT_RETAINED_MAX) return;
    s_retained.magic = 0;
    memcpy(s_retained.data, data, size);
    s_retained.size = (uint32_t)size;
    s_retained.check = retained_check((uint32_t)size, s_retained.data);
    s_retained.magic = RETAINED_MAGIC;
}

bool pos_port_retained_load(void* data, size_t size) {
    if (data == NULL) return false;
    if (s_retained.magic != RETAINED_MAGIC || s_retained.size != size || size > POS_PORT_RETAINED_MAX) {
        return false;
    }
    if (s_retained.check != retained_check(s_retained.size, s_retained.data)) return false;
    memcpy(data, s_retained.data, size);
    return true;
}

void pos_port_retained_clear(void) {
    s_retained.magic = 0;
    s_retained.size = 0;
    s_retained.check = 0;
}

void pos_port_restart(void) {
    esp_restart();
}

// ---------------------------------------------------------------------------
// Once
// ---------------------------------------------------------------------------

bool pos_port_once(PosPortOnce* once, bool (*init)(void)) {
    for (;;) {
        int state = __atomic_load_n(&once->state, __ATOMIC_ACQUIRE);
        if (state == 2) return true;
        if (state == 0) {
            int expected = 0;
            if (__atomic_compare_exchange_n(&once->state, &expected, 1, false, __ATOMIC_ACQ_REL,
                                            __ATOMIC_ACQUIRE)) {
                bool ok = init();
                __atomic_store_n(&once->state, ok ? 2 : 0, __ATOMIC_RELEASE);
                return ok;
            }
            continue;
        }
        vTaskDelay(1);
    }
}
