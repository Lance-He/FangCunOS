/*
 * fc_record: the service registry. A fixed table of 16 entries under one lock;
 * fc_record_open() waits on a condition that every create broadcasts.
 */
#include <stdbool.h>
#include <string.h>

#include "fc_core_internal.h"
#include "fc_port.h"
#include "fc_record.h"

#define FC_RECORD_CAPACITY 16

typedef struct {
    bool used;
    char name[FC_RECORD_NAME_MAX + 1];
    void* data;
    uint32_t holders;
} Record;

static FcPortOnce s_once = FC_PORT_ONCE_INIT;
static FcPortMutex* s_lock;
static FcCond s_created;
static Record s_table[FC_RECORD_CAPACITY];

static bool records_init(void) {
    s_lock = fc_port_mutex_create();
    if (s_lock == NULL) return false;
    if (!fc_cond_init(&s_created)) {
        fc_port_mutex_destroy(s_lock);
        s_lock = NULL;
        return false;
    }
    return true;
}

static bool name_valid(const char* name) {
    if (name == NULL || name[0] == '\0') return false;
    for (size_t i = 0; i <= FC_RECORD_NAME_MAX; i++) {
        if (name[i] == '\0') return true;
    }
    return false;  // longer than FC_RECORD_NAME_MAX
}

static Record* find_locked(const char* name) {
    for (int i = 0; i < FC_RECORD_CAPACITY; i++) {
        if (s_table[i].used && strcmp(s_table[i].name, name) == 0) return &s_table[i];
    }
    return NULL;
}

FcStatus fc_record_create(const char* name, void* data) {
    if (!name_valid(name) || data == NULL) return FcErrInvalidArg;
    if (!fc_port_once(&s_once, records_init)) return FcErrNoMem;

    FcStatus st = FcErrNoMem;  // table full
    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    if (find_locked(name) != NULL) {
        st = FcErrExists;
    } else {
        for (int i = 0; i < FC_RECORD_CAPACITY; i++) {
            Record* r = &s_table[i];
            if (!r->used) {
                r->used = true;
                strcpy(r->name, name);
                r->data = data;
                r->holders = 0;
                fc_cond_broadcast(&s_created);
                st = FcOk;
                break;
            }
        }
    }
    fc_port_mutex_unlock(s_lock);
    return st;
}

void* fc_record_open(const char* name, uint32_t timeout_ms) {
    if (!name_valid(name)) return NULL;
    if (!fc_port_once(&s_once, records_init)) return NULL;
    const uint64_t deadline = fc_deadline_from_timeout(timeout_ms);

    void* data = NULL;
    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    for (;;) {
        Record* r = find_locked(name);
        if (r != NULL) {
            r->holders++;
            data = r->data;
            break;
        }
        if (fc_deadline_remaining(deadline) == 0) break;
        fc_cond_wait(&s_created, s_lock, deadline);
    }
    fc_port_mutex_unlock(s_lock);
    return data;
}

FcStatus fc_record_close(const char* name) {
    if (!name_valid(name)) return FcErrInvalidArg;
    if (!fc_port_once(&s_once, records_init)) return FcErrNoMem;

    FcStatus st;
    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    Record* r = find_locked(name);
    if (r == NULL) {
        st = FcErrNotFound;
    } else if (r->holders == 0) {
        st = FcErrInvalidState;
    } else {
        r->holders--;
        st = FcOk;
    }
    fc_port_mutex_unlock(s_lock);
    return st;
}

FcStatus fc_record_destroy(const char* name) {
    if (!name_valid(name)) return FcErrInvalidArg;
    if (!fc_port_once(&s_once, records_init)) return FcErrNoMem;

    FcStatus st;
    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    Record* r = find_locked(name);
    if (r == NULL) {
        st = FcErrNotFound;
    } else if (r->holders > 0) {
        st = FcErrInvalidState;
    } else {
        memset(r, 0, sizeof(*r));
        st = FcOk;
    }
    fc_port_mutex_unlock(s_lock);
    return st;
}
