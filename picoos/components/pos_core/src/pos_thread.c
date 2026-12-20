/*
 * pos_thread: named threads with join, exit code and owner tag.
 *
 * Every thread started here runs thread_main(), which registers the handle
 * under the native thread id for pos_thread_current(), runs the body, then
 * unregisters and signals `done`. The handle outlives the native thread until
 * pos_thread_free().
 */
#include <stdlib.h>
#include <string.h>

#include "pos_core_internal.h"
#include "pos_log.h"
#include "pos_port.h"
#include "pos_thread.h"

#define TAG "pos_thread"
#define POS_THREAD_DEFAULT_STACK 4096u
#define POS_THREAD_NAME_SIZE 16u

struct PosThread {
    PosThread* next;          ///< registry link while the body runs
    char name[POS_THREAD_NAME_SIZE];
    uint32_t app_id;
    PosThreadFn fn;
    void* ctx;
    uintptr_t native_id;      ///< set by the thread itself, under s_lock
    PosPortSem* done;         ///< given once when the body has returned (max 1)
    int32_t exit_code;
    bool finished;            ///< under s_lock
    bool detached;            ///< pos_thread_free() came first; the thread frees itself
};

static PosPortOnce s_once = POS_PORT_ONCE_INIT;
static PosPortMutex* s_lock;       // guards the registry and the state flags above
static PosThread* s_running;       // registry: threads whose body is running

static bool registry_init(void) {
    s_lock = pos_port_mutex_create();
    return s_lock != NULL;
}

static bool registry_ready(void) {
    return pos_port_once(&s_once, registry_init);
}

static void registry_remove_locked(PosThread* thread) {
    for (PosThread** p = &s_running; *p != NULL; p = &(*p)->next) {
        if (*p == thread) {
            *p = thread->next;
            thread->next = NULL;
            return;
        }
    }
}

static PosThread* registry_find_locked(uintptr_t id) {
    for (PosThread* t = s_running; t != NULL; t = t->next) {
        if (t->native_id == id) return t;
    }
    return NULL;
}

static void thread_destroy(PosThread* thread) {
    pos_port_sem_destroy(thread->done);
    free(thread);
}

static void thread_main(void* arg) {
    PosThread* self = arg;

    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    self->native_id = pos_port_thread_id();
    self->next = s_running;
    s_running = self;
    pos_port_mutex_unlock(s_lock);

    const int32_t code = self->fn(self->ctx);

    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    registry_remove_locked(self);
    self->exit_code = code;
    self->finished = true;
    const bool detached = self->detached;
    // Given under the lock: pos_thread_free() takes the lock before it destroys
    // the semaphore, so it cannot do so while this give is still in progress.
    if (!detached) pos_port_sem_give(self->done);
    pos_port_mutex_unlock(s_lock);
    // Nothing below may touch *self unless this thread owns it.
    if (detached) thread_destroy(self);
}

PosThread* pos_thread_start(const PosThreadConfig* config, PosThreadFn fn, void* ctx) {
    if (config == NULL || fn == NULL || config->name == NULL) return NULL;
    if ((int)config->priority < (int)PosPriorityIdle || (int)config->priority > (int)PosPriorityHighest) {
        return NULL;
    }
    if (config->core != POS_CORE_ANY && config->core != 0 && config->core != 1) return NULL;
    if (!registry_ready()) return NULL;

    PosThread* t = calloc(1, sizeof(*t));
    if (t == NULL) return NULL;
    t->done = pos_port_sem_create(1, 0);
    if (t->done == NULL) {
        free(t);
        return NULL;
    }
    strncpy(t->name, config->name, POS_THREAD_NAME_SIZE - 1);
    t->name[POS_THREAD_NAME_SIZE - 1] = '\0';
    t->app_id = config->app_id;
    t->fn = fn;
    t->ctx = ctx;

    const PosPortThreadConfig native = {
        .name = t->name,
        .stack_size = config->stack_size != 0 ? config->stack_size : POS_THREAD_DEFAULT_STACK,
        .priority = (int)config->priority,
        .core = config->core,
    };
    if (!pos_port_thread_create(&native, thread_main, t)) {
        thread_destroy(t);
        return NULL;
    }
    return t;
}

PosStatus pos_thread_join(PosThread* thread, uint32_t timeout_ms, int32_t* exit_code) {
    if (thread == NULL) return PosErrInvalidArg;
    if (pos_thread_current() == thread) return PosErrInvalidState;
    if (!pos_port_sem_take(thread->done, timeout_ms)) return PosErrTimeout;
    // Leave `done` signalled so that a second join also succeeds at once.
    pos_port_sem_give(thread->done);
    if (exit_code != NULL) *exit_code = thread->exit_code;
    return PosOk;
}

void pos_thread_free(PosThread* thread) {
    if (thread == NULL) return;
    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    const bool finished = thread->finished;
    if (!finished) thread->detached = true;
    pos_port_mutex_unlock(s_lock);
    if (finished) {
        thread_destroy(thread);
    } else {
        // Contract violation (free before a successful join). Do not free memory
        // the thread still uses; it releases the handle itself when it returns.
        POS_LOGW(TAG, "free of running thread %s: deferred to its exit", thread->name);
    }
}

PosThread* pos_thread_current(void) {
    if (!registry_ready()) return NULL;
    const uintptr_t id = pos_port_thread_id();
    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    PosThread* t = registry_find_locked(id);
    pos_port_mutex_unlock(s_lock);
    return t;
}

const char* pos_thread_name(const PosThread* thread) {
    return thread != NULL ? thread->name : "";
}

uint32_t pos_thread_current_app(void) {
    PosThread* t = pos_thread_current();
    return t != NULL ? t->app_id : POS_APP_NONE;
}

uint32_t pos_thread_describe_current(char* name, uint32_t name_size, uint32_t timeout_ms) {
    if (name == NULL || name_size == 0) return POS_APP_NONE;
    const char* found = NULL;
    uint32_t app = POS_APP_NONE;
    bool locked = false;
    if (registry_ready() && pos_port_mutex_lock(s_lock, timeout_ms)) {
        locked = true;
        PosThread* t = registry_find_locked(pos_port_thread_id());
        if (t != NULL) {
            found = t->name;
            app = t->app_id;
        }
    }
    if (found == NULL) found = pos_port_thread_native_name();
    strncpy(name, found != NULL ? found : "", name_size - 1);
    name[name_size - 1] = '\0';
    if (locked) pos_port_mutex_unlock(s_lock);
    return app;
}
