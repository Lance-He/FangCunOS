/*
 * Pure parts of M5: crash table, resume rules, link app control (fc_app_guard.h).
 */
#include "fc_app_guard.h"

#include <stdio.h>
#include <string.h>

#include "fc_svc_util.h"

/* ---- Crash table ---- */

void fc_cg_init(FcCgTable* t) {
    if (t != NULL) memset(t, 0, sizeof(*t));
}

uint32_t fc_cg_id_crc(const char* id) { return id != NULL ? fc_crc32_update(0, id, strlen(id)) : 0; }

static int find(const FcCgTable* t, uint32_t id_crc) {
    for (int i = 0; i < t->count; i++) {
        if (t->e[i].id_crc == id_crc) return i;
    }
    return -1;
}

static void drop(FcCgTable* t, int i) {
    memmove(&t->e[i], &t->e[i + 1], sizeof(t->e[0]) * (size_t)(t->count - i - 1));
    t->count--;
}

uint8_t fc_cg_get(const FcCgTable* t, uint32_t id_crc) {
    if (t == NULL) return 0;
    const int i = find(t, id_crc);
    return i >= 0 ? t->e[i].crashes : 0;
}

bool fc_cg_set(FcCgTable* t, uint32_t id_crc, uint8_t crashes) {
    if (t == NULL) return false;
    if (crashes > FC_CG_LIMIT) crashes = FC_CG_LIMIT;
    const int i = find(t, id_crc);
    if (crashes == 0) {
        if (i < 0) return false;
        drop(t, i);
        return true;
    }
    if (i >= 0 && t->e[i].crashes == crashes && i == t->count - 1) return false;
    if (i >= 0) {
        drop(t, i);
    } else if (t->count == FC_CG_MAX) {
        drop(t, 0);   // full: the oldest record goes
    }
    t->e[t->count].id_crc = id_crc;
    t->e[t->count].crashes = crashes;
    t->count++;
    return true;
}

uint8_t fc_cg_bump(FcCgTable* t, uint32_t id_crc) {
    if (t == NULL) return 0;
    const uint8_t now = fc_cg_get(t, id_crc);
    const uint8_t next = now >= FC_CG_LIMIT ? FC_CG_LIMIT : (uint8_t)(now + 1);
    (void)fc_cg_set(t, id_crc, next);
    return next;
}

size_t fc_cg_encode(const FcCgTable* t, uint8_t* out, size_t size) {
    if (t == NULL || out == NULL || t->count < 0 || t->count > FC_CG_MAX) return 0;
    const size_t need = 4 + 5 * (size_t)t->count;
    if (size < need) return 0;
    out[0] = 'C';
    out[1] = 'G';
    out[2] = 1;
    out[3] = (uint8_t)t->count;
    for (int i = 0; i < t->count; i++) {
        uint8_t* p = out + 4 + 5 * i;
        const uint32_t c = t->e[i].id_crc;
        p[0] = (uint8_t)c;
        p[1] = (uint8_t)(c >> 8);
        p[2] = (uint8_t)(c >> 16);
        p[3] = (uint8_t)(c >> 24);
        p[4] = t->e[i].crashes;
    }
    return need;
}

bool fc_cg_decode(FcCgTable* t, const uint8_t* in, size_t len) {
    if (t == NULL) return false;
    fc_cg_init(t);
    if (in == NULL || len < 4 || in[0] != 'C' || in[1] != 'G' || in[2] != 1) return false;
    const int n = in[3];
    if (n > FC_CG_MAX || len != 4 + 5 * (size_t)n) return false;
    FcCgTable tmp;
    fc_cg_init(&tmp);
    for (int i = 0; i < n; i++) {
        const uint8_t* p = in + 4 + 5 * i;
        const uint32_t c = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        if (p[4] == 0 || p[4] > FC_CG_LIMIT || find(&tmp, c) >= 0) return false;
        tmp.e[i].id_crc = c;
        tmp.e[i].crashes = p[4];
        tmp.count++;
    }
    *t = tmp;
    return true;
}

/* ---- Resume ---- */

bool fc_resume_should_record(FcResumeWhy why, bool app_in_front) {
    if (!app_in_front) return false;
    return why == FcResumeSleepSoft || why == FcResumeSleepOff;
}

bool fc_resume_take(const FcResumeStore* store, void* ctx, char* dir, size_t dir_size) {
    if (dir != NULL && dir_size > 0) dir[0] = '\0';
    if (store == NULL || store->read == NULL || store->erase == NULL || dir == NULL || dir_size == 0) return false;
    if (!store->read(ctx, dir, dir_size) || dir[0] == '\0') {
        dir[0] = '\0';
        return false;
    }
    if (!store->erase(ctx)) {
        dir[0] = '\0';   // could not erase: launching could loop through restarts
        return false;
    }
    return true;
}

/* ---- App control ---- */

static void set_reason(char* reason, size_t size, const char* text) {
    if (reason != NULL && size > 0) fc_utf8_copy(reason, size, text != NULL ? text : "");
}

static bool check_app(const FcAppCtlApp* app, char* reason, size_t reason_size) {
    if (!app->runnable) {
        set_reason(reason, reason_size, app->reason[0] != '\0' ? app->reason : "无法运行");
        return false;
    }
    if (app->disabled) {
        set_reason(reason, reason_size, FC_APPCTL_DISABLED_REASON);
        return false;
    }
    return true;
}

FcLinkAppResult fc_appctl_launch(const FcAppCtlOps* ops, void* ctx, bool locked, bool updating, const char* dir,
                                   char* reason, size_t reason_size) {
    set_reason(reason, reason_size, "");
    if (locked) return FcLinkAppLocked;
    if (updating) return FcLinkAppBusy;
    FcAppCtlApp app;
    memset(&app, 0, sizeof(app));
    if (dir == NULL || !ops->find(ctx, dir, &app)) return FcLinkAppNotFound;
    if (!check_app(&app, reason, reason_size)) return FcLinkAppNotRunnable;
    char running[72];
    if (ops->running_dir(ctx, running, sizeof(running))) {
        if (strcmp(running, dir) == 0) return FcLinkAppOk;   // already in front
        if (!ops->close_app(ctx, FC_APPCTL_CLOSE_MS)) return FcLinkAppBusy;
    }
    char why[96] = "";
    if (!ops->launch(ctx, app.index, why, sizeof(why))) {
        set_reason(reason, reason_size, why[0] != '\0' ? why : "程序加载失败");
        return FcLinkAppFailed;
    }
    return FcLinkAppOk;
}

FcLinkAppResult fc_appctl_stop(const FcAppCtlOps* ops, void* ctx, bool locked, bool updating, bool* stopped) {
    if (stopped != NULL) *stopped = false;
    if (locked) return FcLinkAppLocked;
    if (updating) return FcLinkAppBusy;
    char running[72];
    if (!ops->running_dir(ctx, running, sizeof(running))) return FcLinkAppOk;
    if (!ops->close_app(ctx, FC_APPCTL_CLOSE_MS)) return FcLinkAppBusy;
    if (stopped != NULL) *stopped = true;
    return FcLinkAppOk;
}

FcLinkAppResult fc_appctl_enable(const FcAppCtlOps* ops, void* ctx, const char* dir) {
    FcAppCtlApp app;
    memset(&app, 0, sizeof(app));
    if (dir == NULL || !ops->find(ctx, dir, &app)) return FcLinkAppNotFound;
    ops->enable(ctx, app.index);
    return FcLinkAppOk;
}

FcResumeResult fc_appctl_resume(const FcAppCtlOps* ops, void* ctx, const char* dir) {
    if (dir == NULL || dir[0] == '\0') return FcResumeNone;
    FcAppCtlApp app;
    memset(&app, 0, sizeof(app));
    if (!ops->find(ctx, dir, &app)) return FcResumeGone;
    if (!app.runnable) return FcResumeNotRunnable;
    if (app.disabled) return FcResumeDisabled;
    char why[96];
    return ops->launch(ctx, app.index, why, sizeof(why)) ? FcResumeLaunched : FcResumeLaunchFailed;
}
