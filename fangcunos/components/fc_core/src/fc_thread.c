/*
 * fc_thread: named threads with join, exit code and owner tag.
 *
 * Every thread started here runs thread_main(), which registers the handle
 * under the native thread id for fc_thread_current(), runs the body, then
 * unregisters and signals `done`. The handle outlives the native thread until
 * fc_thread_free().
 */
#include <stdlib.h>
#include <string.h>

#include "fc_core_internal.h"
#include "fc_log.h"
#include "fc_port.h"
#include "fc_thread.h"

#define TAG "fc_thread"
#define FC_THREAD_DEFAULT_STACK 4096u
#define FC_THREAD_NAME_SIZE 16u

struct FcThread {
    FcThread* next;          ///< registry link while the body runs
    char name[FC_THREAD_NAME_SIZE];
    uint32_t app_id;
    FcThreadFn fn;
    void* ctx;
    uintptr_t native_id;      ///< set by the thread itself, under s_lock
    FcPortSem* done;         ///< given once when the body has returned (max 1)
    int32_t exit_code;
    bool finished;            ///< under s_lock
    bool detached;            ///< fc_thread_free() came first; the thread frees itself
};

static FcPortOnce s_once = FC_PORT_ONCE_INIT;
static FcPortMutex* s_lock;       // guards the registry and the state flags above
static FcThread* s_running;       // registry: threads whose body is running

static bool registry_init(void) {
    s_lock = fc_port_mutex_create();
    return s_lock != NULL;
}

static bool registry_ready(void) {
    return fc_port_once(&s_once, registry_init);
}

static void registry_remove_locked(FcThread* thread) {
    for (FcThread** p = &s_running; *p != NULL; p = &(*p)->next) {
        if (*p == thread) {
            *p = thread->next;
            thread->next = NULL;
            return;
        }
    }
}

static FcThread* registry_find_locked(uintptr_t id) {
    for (FcThread* t = s_running; t != NULL; t = t->next) {
        if (t->native_id == id) return t;
    }
    return NULL;
}

static void thread_destroy(FcThread* thread) {
    fc_port_sem_destroy(thread->done);
    free(thread);
}

static void thread_main(void* arg) {
    FcThread* self = arg;

    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    self->native_id = fc_port_thread_id();
    self->next = s_running;
    s_running = self;
    fc_port_mutex_unlock(s_lock);

    const int32_t code = self->fn(self->ctx);

    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    registry_remove_locked(self);
    self->exit_code = code;
    self->finished = true;
    const bool detached = self->detached;
    // Given under the lock: fc_thread_free() takes the lock before it destroys
    // the semaphore, so it cannot do so while this give is still in progress.
    if (!detached) fc_port_sem_give(self->done);
    fc_port_mutex_unlock(s_lock);
    // Nothing below may touch *self unless this thread owns it.
    if (detached) thread_destroy(self);
}

FcThread* fc_thread_start(const FcThreadConfig* config, FcThreadFn fn, void* ctx) {
    if (config == NULL || fn == NULL || config->name == NULL) return NULL;
    if ((int)config->priority < (int)FcPriorityIdle || (int)config->priority > (int)FcPriorityHighest) {
        return NULL;
    }
    if (config->core != FC_CORE_ANY && config->core != 0 && config->core != 1) return NULL;
    if (!registry_ready()) return NULL;

    FcThread* t = calloc(1, sizeof(*t));
    if (t == NULL) return NULL;
    t->done = fc_port_sem_create(1, 0);
    if (t->done == NULL) {
        free(t);
        return NULL;
    }
    strncpy(t->name, config->name, FC_THREAD_NAME_SIZE - 1);
    t->name[FC_THREAD_NAME_SIZE - 1] = '\0';
    t->app_id = config->app_id;
    t->fn = fn;
    t->ctx = ctx;

    const FcPortThreadConfig native = {
        .name = t->name,
        .stack_size = config->stack_size != 0 ? config->stack_size : FC_THREAD_DEFAULT_STACK,
        .priority = (int)config->priority,
        .core = config->core,
    };
    if (!fc_port_thread_create(&native, thread_main, t)) {
        thread_destroy(t);
        return NULL;
    }
    return t;
}

FcStatus fc_thread_join(FcThread* thread, uint32_t timeout_ms, int32_t* exit_code) {
    if (thread == NULL) return FcErrInvalidArg;
    if (fc_thread_current() == thread) return FcErrInvalidState;
    if (!fc_port_sem_take(thread->done, timeout_ms)) return FcErrTimeout;
    // Leave `done` signalled so that a second join also succeeds at once.
    fc_port_sem_give(thread->done);
    if (exit_code != NULL) *exit_code = thread->exit_code;
    return FcOk;
}

void fc_thread_free(FcThread* thread) {
    if (thread == NULL) return;
    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    const bool finished = thread->finished;
    if (!finished) thread->detached = true;
    fc_port_mutex_unlock(s_lock);
    if (finished) {
        thread_destroy(thread);
    } else {
        // Contract violation (free before a successful join). Do not free memory
        // the thread still uses; it releases the handle itself when it returns.
        FC_LOGW(TAG, "free of running thread %s: deferred to its exit", thread->name);
    }
}

FcThread* fc_thread_current(void) {
    if (!registry_ready()) return NULL;
    const uintptr_t id = fc_port_thread_id();
    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    FcThread* t = registry_find_locked(id);
    fc_port_mutex_unlock(s_lock);
    return t;
}

const char* fc_thread_name(const FcThread* thread) {
    return thread != NULL ? thread->name : "";
}

uint32_t fc_thread_current_app(void) {
    FcThread* t = fc_thread_current();
    return t != NULL ? t->app_id : FC_APP_NONE;
}

uint32_t fc_thread_describe_current(char* name, uint32_t name_size, uint32_t timeout_ms) {
    if (name == NULL || name_size == 0) return FC_APP_NONE;
    const char* found = NULL;
    uint32_t app = FC_APP_NONE;
    bool locked = false;
    if (registry_ready() && fc_port_mutex_lock(s_lock, timeout_ms)) {
        locked = true;
        FcThread* t = registry_find_locked(fc_port_thread_id());
        if (t != NULL) {
            found = t->name;
            app = t->app_id;
        }
    }
    if (found == NULL) found = fc_port_thread_native_name();
    strncpy(name, found != NULL ? found : "", name_size - 1);
    name[name_size - 1] = '\0';
    if (locked) fc_port_mutex_unlock(s_lock);
    return app;
}
