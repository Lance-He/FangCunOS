/*
 * pos_record: the service registry. A fixed table of 16 entries under one lock;
 * pos_record_open() waits on a condition that every create broadcasts.
 */
#include <stdbool.h>
#include <string.h>

#include "pos_core_internal.h"
#include "pos_port.h"
#include "pos_record.h"

#define POS_RECORD_CAPACITY 16

typedef struct {
    bool used;
    char name[POS_RECORD_NAME_MAX + 1];
    void* data;
    uint32_t holders;
} Record;

static PosPortOnce s_once = POS_PORT_ONCE_INIT;
static PosPortMutex* s_lock;
static PosCond s_created;
static Record s_table[POS_RECORD_CAPACITY];

static bool records_init(void) {
    s_lock = pos_port_mutex_create();
    if (s_lock == NULL) return false;
    if (!pos_cond_init(&s_created)) {
        pos_port_mutex_destroy(s_lock);
        s_lock = NULL;
        return false;
    }
    return true;
}

static bool name_valid(const char* name) {
    if (name == NULL || name[0] == '\0') return false;
    for (size_t i = 0; i <= POS_RECORD_NAME_MAX; i++) {
        if (name[i] == '\0') return true;
    }
    return false;  // longer than POS_RECORD_NAME_MAX
}

static Record* find_locked(const char* name) {
    for (int i = 0; i < POS_RECORD_CAPACITY; i++) {
        if (s_table[i].used && strcmp(s_table[i].name, name) == 0) return &s_table[i];
    }
    return NULL;
}

PosStatus pos_record_create(const char* name, void* data) {
    if (!name_valid(name) || data == NULL) return PosErrInvalidArg;
    if (!pos_port_once(&s_once, records_init)) return PosErrNoMem;

    PosStatus st = PosErrNoMem;  // table full
    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    if (find_locked(name) != NULL) {
        st = PosErrExists;
    } else {
        for (int i = 0; i < POS_RECORD_CAPACITY; i++) {
            Record* r = &s_table[i];
            if (!r->used) {
                r->used = true;
                strcpy(r->name, name);
                r->data = data;
                r->holders = 0;
                pos_cond_broadcast(&s_created);
                st = PosOk;
                break;
            }
        }
    }
    pos_port_mutex_unlock(s_lock);
    return st;
}

void* pos_record_open(const char* name, uint32_t timeout_ms) {
    if (!name_valid(name)) return NULL;
    if (!pos_port_once(&s_once, records_init)) return NULL;
    const uint64_t deadline = pos_deadline_from_timeout(timeout_ms);

    void* data = NULL;
    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    for (;;) {
        Record* r = find_locked(name);
        if (r != NULL) {
            r->holders++;
            data = r->data;
            break;
        }
        if (pos_deadline_remaining(deadline) == 0) break;
        pos_cond_wait(&s_created, s_lock, deadline);
    }
    pos_port_mutex_unlock(s_lock);
    return data;
}

PosStatus pos_record_close(const char* name) {
    if (!name_valid(name)) return PosErrInvalidArg;
    if (!pos_port_once(&s_once, records_init)) return PosErrNoMem;

    PosStatus st;
    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    Record* r = find_locked(name);
    if (r == NULL) {
        st = PosErrNotFound;
    } else if (r->holders == 0) {
        st = PosErrInvalidState;
    } else {
        r->holders--;
        st = PosOk;
    }
    pos_port_mutex_unlock(s_lock);
    return st;
}

PosStatus pos_record_destroy(const char* name) {
    if (!name_valid(name)) return PosErrInvalidArg;
    if (!pos_port_once(&s_once, records_init)) return PosErrNoMem;

    PosStatus st;
    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    Record* r = find_locked(name);
    if (r == NULL) {
        st = PosErrNotFound;
    } else if (r->holders > 0) {
        st = PosErrInvalidState;
    } else {
        memset(r, 0, sizeof(*r));
        st = PosOk;
    }
    pos_port_mutex_unlock(s_lock);
    return st;
}
