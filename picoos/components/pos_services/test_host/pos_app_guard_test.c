/*
 * Host tests for logic/pos_app_guard.c (M5 spec §4, §5, §6.1): the crash table and
 * its NVS blob, the resume rules ("erase first, then launch"; four cases that never
 * record), and every answer of the link's launch / stop / enable.
 */
#include <stdio.h>
#include <string.h>

#include "pos_app_guard.h"
#include "pos_test.h"

/* ---- Crash table ---- */

POS_TEST(crash_count_bump_clear_disable) {
    PosCgTable t;
    pos_cg_init(&t);
    const uint32_t a = pos_cg_id_crc("com.picoos.crash");
    const uint32_t b = pos_cg_id_crc("com.picoos.hello");
    POS_EXPECT(a != b);
    POS_EXPECT_EQ_INT(pos_cg_id_crc("123456789"), (int)0xCBF43926u);   // the zlib CRC-32
    POS_EXPECT_EQ_INT(pos_cg_get(&t, a), 0);
    POS_EXPECT(!pos_cg_disabled(0));
    // One crash: counted, still enabled.
    POS_EXPECT_EQ_INT(pos_cg_bump(&t, a), 1);
    POS_EXPECT_EQ_INT(pos_cg_get(&t, a), 1);
    POS_EXPECT(!pos_cg_disabled(pos_cg_get(&t, a)));
    POS_EXPECT_EQ_INT(pos_cg_get(&t, b), 0);
    // A normal return in between clears it: two crashes that are not in a row do not disable.
    POS_EXPECT(pos_cg_set(&t, a, 0));
    POS_EXPECT_EQ_INT(t.count, 0);
    POS_EXPECT(!pos_cg_set(&t, a, 0));                       // nothing to clear
    POS_EXPECT_EQ_INT(pos_cg_bump(&t, a), 1);
    // Second in a row: disabled.
    POS_EXPECT_EQ_INT(pos_cg_bump(&t, a), 2);
    POS_EXPECT(pos_cg_disabled(pos_cg_get(&t, a)));
    // Capped at the limit.
    POS_EXPECT_EQ_INT(pos_cg_bump(&t, a), POS_CG_LIMIT);
    POS_EXPECT_EQ_INT(t.count, 1);
    // Enabled again by the user (or reinstalled): cleared.
    POS_EXPECT(pos_cg_set(&t, a, 0));
    POS_EXPECT_EQ_INT(pos_cg_get(&t, a), 0);
    POS_EXPECT(!pos_cg_disabled(pos_cg_get(&t, a)));
    // Disabled by hand (tests): straight to the limit.
    POS_EXPECT(pos_cg_set(&t, b, 9));
    POS_EXPECT_EQ_INT(pos_cg_get(&t, b), POS_CG_LIMIT);
    POS_EXPECT(pos_cg_disabled(pos_cg_get(&t, b)));
}

POS_TEST(crash_table_keeps_16_newest) {
    PosCgTable t;
    pos_cg_init(&t);
    char id[32];
    for (int i = 0; i < POS_CG_MAX; i++) {
        snprintf(id, sizeof id, "com.test.app%02d", i);
        (void)pos_cg_bump(&t, pos_cg_id_crc(id));
    }
    POS_EXPECT_EQ_INT(t.count, POS_CG_MAX);
    // app00 crashes again: it becomes the newest, so app01 is now the oldest.
    POS_EXPECT_EQ_INT(pos_cg_bump(&t, pos_cg_id_crc("com.test.app00")), 2);
    POS_EXPECT_EQ_INT(t.count, POS_CG_MAX);
    // A 17th app: the oldest record (app01) goes.
    POS_EXPECT_EQ_INT(pos_cg_bump(&t, pos_cg_id_crc("com.test.app16")), 1);
    POS_EXPECT_EQ_INT(t.count, POS_CG_MAX);
    POS_EXPECT_EQ_INT(pos_cg_get(&t, pos_cg_id_crc("com.test.app01")), 0);
    POS_EXPECT_EQ_INT(pos_cg_get(&t, pos_cg_id_crc("com.test.app00")), 2);
    POS_EXPECT_EQ_INT(pos_cg_get(&t, pos_cg_id_crc("com.test.app02")), 1);
    POS_EXPECT_EQ_INT(pos_cg_get(&t, pos_cg_id_crc("com.test.app16")), 1);
    // And the next one drops app02.
    (void)pos_cg_bump(&t, pos_cg_id_crc("com.test.app17"));
    POS_EXPECT_EQ_INT(pos_cg_get(&t, pos_cg_id_crc("com.test.app02")), 0);
    POS_EXPECT_EQ_INT(t.count, POS_CG_MAX);
    // An uninstall drops a record and makes room.
    POS_EXPECT(pos_cg_set(&t, pos_cg_id_crc("com.test.app17"), 0));
    POS_EXPECT_EQ_INT(t.count, POS_CG_MAX - 1);
}

POS_TEST(crash_table_blob) {
    PosCgTable t, back;
    pos_cg_init(&t);
    uint8_t blob[POS_CG_BLOB_MAX];
    size_t n = pos_cg_encode(&t, blob, sizeof blob);
    POS_EXPECT_EQ_INT((int)n, 4);
    POS_EXPECT(pos_cg_decode(&back, blob, n));
    POS_EXPECT_EQ_INT(back.count, 0);
    char id[32];
    for (int i = 0; i < POS_CG_MAX; i++) {
        snprintf(id, sizeof id, "com.test.app%02d", i);
        (void)pos_cg_bump(&t, pos_cg_id_crc(id));
        if (i % 3 == 0) (void)pos_cg_bump(&t, pos_cg_id_crc(id));
    }
    n = pos_cg_encode(&t, blob, sizeof blob);
    POS_EXPECT_EQ_INT((int)n, POS_CG_BLOB_MAX);
    POS_EXPECT(pos_cg_decode(&back, blob, n));
    POS_EXPECT_EQ_INT(back.count, t.count);
    POS_EXPECT(memcmp(back.e, t.e, sizeof t.e) == 0);
    POS_EXPECT_EQ_INT((int)pos_cg_encode(&t, blob, 10), 0);        // too small
    // Anything else reads as an empty table.
    uint8_t bad[POS_CG_BLOB_MAX];
    memcpy(bad, blob, n);
    bad[0] = 'X';
    POS_EXPECT(!pos_cg_decode(&back, bad, n));
    POS_EXPECT_EQ_INT(back.count, 0);
    memcpy(bad, blob, n);
    bad[2] = 2;                                                    // version
    POS_EXPECT(!pos_cg_decode(&back, bad, n));
    POS_EXPECT(!pos_cg_decode(&back, blob, n - 1));                // length
    memcpy(bad, blob, n);
    bad[3] = POS_CG_MAX + 1;                                       // count
    POS_EXPECT(!pos_cg_decode(&back, bad, n));
    memcpy(bad, blob, n);
    bad[4 + 4] = 0;                                                // a zero count
    POS_EXPECT(!pos_cg_decode(&back, bad, n));
    memcpy(bad, blob, n);
    memcpy(bad + 4 + 5, bad + 4, 4);                               // duplicate key
    POS_EXPECT(!pos_cg_decode(&back, bad, n));
    POS_EXPECT(!pos_cg_decode(&back, NULL, 0));
}

/* ---- Resume ---- */

POS_TEST(resume_records_only_auto_soft_or_off_sleep) {
    POS_EXPECT(pos_resume_should_record(PosResumeSleepSoft, true));
    POS_EXPECT(pos_resume_should_record(PosResumeSleepOff, true));
    // No app in front: nothing.
    POS_EXPECT(!pos_resume_should_record(PosResumeSleepSoft, false));
    POS_EXPECT(!pos_resume_should_record(PosResumeSleepOff, false));
    // Light sleep keeps the app running.
    POS_EXPECT(!pos_resume_should_record(PosResumeSleepLight, true));
    // The four cases that never record (spec §5).
    POS_EXPECT(!pos_resume_should_record(PosResumeShutdownKey, true));
    POS_EXPECT(!pos_resume_should_record(PosResumeShutdownBattery, true));
    POS_EXPECT(!pos_resume_should_record(PosResumeShutdownAutoOff, true));
    POS_EXPECT(!pos_resume_should_record(PosResumeCrash, true));
}

typedef struct {
    char stored[72];
    bool has;
    bool erase_fails;
    int reads, erases;
    int order;          // 1 = read, 2 = erase, 3 = launch, recorded in sequence
    int seq[8];
    int nseq;
} FakeStore;

static bool fs_read(void* ctx, char* dir, size_t n) {
    FakeStore* f = ctx;
    f->reads++;
    if (f->nseq < 8) f->seq[f->nseq++] = 1;
    if (!f->has) return false;
    snprintf(dir, n, "%s", f->stored);
    return true;
}

static bool fs_erase(void* ctx) {
    FakeStore* f = ctx;
    f->erases++;
    if (f->nseq < 8) f->seq[f->nseq++] = 2;
    if (f->erase_fails) return false;
    f->has = false;
    f->stored[0] = '\0';
    return true;
}

static const PosResumeStore k_store = { fs_read, fs_erase };

POS_TEST(resume_erased_before_anything_starts) {
    FakeStore f;
    memset(&f, 0, sizeof f);
    char dir[72];
    POS_EXPECT(!pos_resume_take(&k_store, &f, dir, sizeof dir));   // nothing stored
    POS_EXPECT_EQ_INT(f.erases, 0);
    POS_EXPECT_EQ_INT(dir[0], '\0');
    // Stored: read, erased, then handed over.
    f.has = true;
    snprintf(f.stored, sizeof f.stored, "%s", "com.picoos.hello");
    POS_EXPECT(pos_resume_take(&k_store, &f, dir, sizeof dir));
    POS_EXPECT(strcmp(dir, "com.picoos.hello") == 0);
    POS_EXPECT_EQ_INT(f.erases, 1);
    POS_EXPECT(!f.has);                                            // gone before any launch
    POS_EXPECT_EQ_INT(f.seq[f.nseq - 2], 1);
    POS_EXPECT_EQ_INT(f.seq[f.nseq - 1], 2);
    // A second boot finds nothing (an app that crashes at once cannot loop).
    POS_EXPECT(!pos_resume_take(&k_store, &f, dir, sizeof dir));
    // The erase fails: nothing is started.
    f.has = true;
    f.erase_fails = true;
    snprintf(f.stored, sizeof f.stored, "%s", "com.picoos.hello");
    POS_EXPECT(!pos_resume_take(&k_store, &f, dir, sizeof dir));
    POS_EXPECT_EQ_INT(dir[0], '\0');
    // An empty string counts as none.
    f.erase_fails = false;
    f.stored[0] = '\0';
    POS_EXPECT(!pos_resume_take(&k_store, &f, dir, sizeof dir));
    POS_EXPECT(!pos_resume_take(NULL, &f, dir, sizeof dir));
}

/* ---- App control ---- */

typedef struct {
    struct {
        const char* dir;
        bool runnable, disabled;
        const char* reason;
    } apps[4];
    int napps;
    const char* running;        // NULL: nothing runs
    bool closes;                // the running app ends when asked
    int close_calls;
    uint32_t close_timeout;
    bool launch_ok;
    int launch_calls, launched;
    int enable_calls, enabled;
    FakeStore* store;           // for the order check of the resume
} FakeCtl;

static bool fc_find(void* ctx, const char* dir, PosAppCtlApp* out) {
    FakeCtl* f = ctx;
    for (int i = 0; i < f->napps; i++) {
        if (strcmp(f->apps[i].dir, dir) == 0) {
            out->index = i;
            out->runnable = f->apps[i].runnable;
            out->disabled = f->apps[i].disabled;
            snprintf(out->reason, sizeof out->reason, "%s", f->apps[i].reason != NULL ? f->apps[i].reason : "");
            return true;
        }
    }
    return false;
}

static bool fc_running(void* ctx, char* out, size_t n) {
    FakeCtl* f = ctx;
    if (f->running == NULL) return false;
    snprintf(out, n, "%s", f->running);
    return true;
}

static bool fc_close(void* ctx, uint32_t timeout_ms) {
    FakeCtl* f = ctx;
    f->close_calls++;
    f->close_timeout = timeout_ms;
    if (f->closes) f->running = NULL;
    return f->closes;
}

static bool fc_launch(void* ctx, int index, char* reason, size_t n) {
    FakeCtl* f = ctx;
    f->launch_calls++;
    f->launched = index;
    if (f->store != NULL && f->store->nseq < 8) f->store->seq[f->store->nseq++] = 3;
    if (!f->launch_ok) {
        snprintf(reason, n, "%s", "缺少接口 esp_restart");
        return false;
    }
    f->running = f->apps[index].dir;
    return true;
}

static void fc_enable(void* ctx, int index) {
    FakeCtl* f = ctx;
    f->enable_calls++;
    f->enabled = index;
    f->apps[index].disabled = false;
}

static const PosAppCtlOps k_ops = { fc_find, fc_running, fc_close, fc_launch, fc_enable };

static FakeCtl fake_ctl(void) {
    FakeCtl f;
    memset(&f, 0, sizeof f);
    f.apps[0].dir = "com.picoos.hello";
    f.apps[0].runnable = true;
    f.apps[1].dir = "com.picoos.crash";
    f.apps[1].runnable = true;
    f.apps[1].disabled = true;
    f.apps[2].dir = "com.other.board";
    f.apps[2].runnable = false;
    f.apps[2].reason = "不是本机型";
    f.apps[3].dir = "com.picoos.hwtest";
    f.apps[3].runnable = true;
    f.napps = 4;
    f.closes = true;
    f.launch_ok = true;
    return f;
}

POS_TEST(link_launch_every_answer) {
    char reason[96];
    // Ok: nothing running.
    FakeCtl f = fake_ctl();
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, false, false, "com.picoos.hello", reason, sizeof reason), PosLinkAppOk);
    POS_EXPECT_EQ_INT(f.launch_calls, 1);
    POS_EXPECT_EQ_INT(f.launched, 0);
    POS_EXPECT_EQ_INT(f.close_calls, 0);
    POS_EXPECT_EQ_INT(reason[0], '\0');
    // Ok: the same app already runs; not restarted.
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, false, false, "com.picoos.hello", reason, sizeof reason), PosLinkAppOk);
    POS_EXPECT_EQ_INT(f.launch_calls, 1);
    POS_EXPECT_EQ_INT(f.close_calls, 0);
    // Ok: another app runs and closes when asked (3 s); then the new one starts.
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, false, false, "com.picoos.hwtest", reason, sizeof reason), PosLinkAppOk);
    POS_EXPECT_EQ_INT(f.close_calls, 1);
    POS_EXPECT_EQ_INT((int)f.close_timeout, 3000);
    POS_EXPECT_EQ_INT(f.launched, 3);
    // Busy: the running app does not close in 3 s; nothing new starts.
    f.closes = false;
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, false, false, "com.picoos.hello", reason, sizeof reason), PosLinkAppBusy);
    POS_EXPECT_EQ_INT(f.launch_calls, 2);
    POS_EXPECT(strcmp(f.running, "com.picoos.hwtest") == 0);
    // Locked: nothing is looked at.
    f = fake_ctl();
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, true, false, "com.picoos.hello", reason, sizeof reason), PosLinkAppLocked);
    POS_EXPECT_EQ_INT(f.launch_calls + f.close_calls, 0);
    // NotFound.
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, false, false, "com.nope", reason, sizeof reason), PosLinkAppNotFound);
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, false, false, NULL, reason, sizeof reason), PosLinkAppNotFound);
    // NotRunnable: disabled, with the reason; the running app is not closed for it.
    f.running = "com.picoos.hwtest";
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, false, false, "com.picoos.crash", reason, sizeof reason),
                      PosLinkAppNotRunnable);
    POS_EXPECT(strcmp(reason, POS_APPCTL_DISABLED_REASON) == 0);
    POS_EXPECT_EQ_INT(f.close_calls, 0);
    // NotRunnable: this firmware cannot run it; its own reason.
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, false, false, "com.other.board", reason, sizeof reason),
                      PosLinkAppNotRunnable);
    POS_EXPECT(strcmp(reason, "不是本机型") == 0);
    POS_EXPECT_EQ_INT(f.launch_calls, 0);
    // Failed: the loader refused; its reason.
    f = fake_ctl();
    f.launch_ok = false;
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, false, false, "com.picoos.hello", reason, sizeof reason),
                      PosLinkAppFailed);
    POS_EXPECT(strcmp(reason, "缺少接口 esp_restart") == 0);
}

POS_TEST(link_stop_and_enable_every_answer) {
    FakeCtl f = fake_ctl();
    bool stopped = true;
    // Nothing running: Ok, stopped false.
    POS_EXPECT_EQ_INT(pos_appctl_stop(&k_ops, &f, false, false, &stopped), PosLinkAppOk);
    POS_EXPECT(!stopped);
    POS_EXPECT_EQ_INT(f.close_calls, 0);
    // Running and closes: Ok, stopped true.
    f.running = "com.picoos.hello";
    POS_EXPECT_EQ_INT(pos_appctl_stop(&k_ops, &f, false, false, &stopped), PosLinkAppOk);
    POS_EXPECT(stopped);
    POS_EXPECT_EQ_INT((int)f.close_timeout, 3000);
    // Does not close in 3 s: Busy (and no restart: the op never restarts).
    f.running = "com.picoos.hello";
    f.closes = false;
    POS_EXPECT_EQ_INT(pos_appctl_stop(&k_ops, &f, false, false, &stopped), PosLinkAppBusy);
    POS_EXPECT(!stopped);
    // Locked.
    const int calls = f.close_calls;
    POS_EXPECT_EQ_INT(pos_appctl_stop(&k_ops, &f, true, false, &stopped), PosLinkAppLocked);
    POS_EXPECT_EQ_INT(f.close_calls, calls);
    POS_EXPECT_EQ_INT(pos_appctl_stop(&k_ops, &f, false, false, NULL), PosLinkAppBusy);   // NULL is fine
    // Enable: Ok (count cleared, not started); NotFound.
    f = fake_ctl();
    POS_EXPECT_EQ_INT(pos_appctl_enable(&k_ops, &f, "com.picoos.crash"), PosLinkAppOk);
    POS_EXPECT_EQ_INT(f.enable_calls, 1);
    POS_EXPECT_EQ_INT(f.enabled, 1);
    POS_EXPECT(!f.apps[1].disabled);
    POS_EXPECT_EQ_INT(f.launch_calls, 0);
    POS_EXPECT_EQ_INT(pos_appctl_enable(&k_ops, &f, "com.picoos.hello"), PosLinkAppOk);   // not disabled: fine
    POS_EXPECT_EQ_INT(pos_appctl_enable(&k_ops, &f, "com.nope"), PosLinkAppNotFound);
    POS_EXPECT_EQ_INT(pos_appctl_enable(&k_ops, &f, NULL), PosLinkAppNotFound);
    POS_EXPECT_EQ_INT(f.enable_calls, 2);
}

// As remote input: refused while a firmware update runs (enable is not).
POS_TEST(link_launch_stop_busy_during_update) {
    char reason[96];
    FakeCtl f = fake_ctl();
    f.running = "com.picoos.hwtest";
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, false, true, "com.picoos.hello", reason, sizeof reason),
                      PosLinkAppBusy);
    POS_EXPECT_EQ_INT(reason[0], '\0');
    bool stopped = true;
    POS_EXPECT_EQ_INT(pos_appctl_stop(&k_ops, &f, false, true, &stopped), PosLinkAppBusy);
    POS_EXPECT(!stopped);
    POS_EXPECT_EQ_INT(f.close_calls + f.launch_calls, 0);         // nothing touched
    POS_EXPECT(strcmp(f.running, "com.picoos.hwtest") == 0);
    // Locked still says Locked.
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, true, true, "com.picoos.hello", reason, sizeof reason),
                      PosLinkAppLocked);
    POS_EXPECT_EQ_INT(pos_appctl_stop(&k_ops, &f, true, true, &stopped), PosLinkAppLocked);
    // Unknown apps are checked after: Busy, not NotFound, while updating.
    POS_EXPECT_EQ_INT(pos_appctl_launch(&k_ops, &f, false, true, "com.nope", reason, sizeof reason), PosLinkAppBusy);
    POS_EXPECT_EQ_INT(pos_appctl_enable(&k_ops, &f, "com.picoos.crash"), PosLinkAppOk);
    POS_EXPECT_EQ_INT(f.enable_calls, 1);
}

POS_TEST(resume_launch_after_erase_and_silent_refusals) {
    FakeStore s;
    memset(&s, 0, sizeof s);
    s.has = true;
    snprintf(s.stored, sizeof s.stored, "%s", "com.picoos.hello");
    FakeCtl f = fake_ctl();
    f.store = &s;
    char dir[72];
    POS_REQUIRE(pos_resume_take(&k_store, &s, dir, sizeof dir));
    POS_EXPECT_EQ_INT(pos_appctl_resume(&k_ops, &f, dir), PosResumeLaunched);
    // read, erase, launch: in that order.
    POS_REQUIRE(s.nseq == 3);
    POS_EXPECT_EQ_INT(s.seq[0], 1);
    POS_EXPECT_EQ_INT(s.seq[1], 2);
    POS_EXPECT_EQ_INT(s.seq[2], 3);
    // Gone, not runnable, disabled: stays on the desktop, nothing started.
    f = fake_ctl();
    POS_EXPECT_EQ_INT(pos_appctl_resume(&k_ops, &f, "com.picoos.removed"), PosResumeGone);
    POS_EXPECT_EQ_INT(pos_appctl_resume(&k_ops, &f, "com.other.board"), PosResumeNotRunnable);
    POS_EXPECT_EQ_INT(pos_appctl_resume(&k_ops, &f, "com.picoos.crash"), PosResumeDisabled);
    POS_EXPECT_EQ_INT(pos_appctl_resume(&k_ops, &f, ""), PosResumeNone);
    POS_EXPECT_EQ_INT(pos_appctl_resume(&k_ops, &f, NULL), PosResumeNone);
    POS_EXPECT_EQ_INT(f.launch_calls, 0);
    f.launch_ok = false;
    POS_EXPECT_EQ_INT(pos_appctl_resume(&k_ops, &f, "com.picoos.hello"), PosResumeLaunchFailed);
}

static const PosTestCase k_cases[] = {
    POS_CASE(crash_count_bump_clear_disable),
    POS_CASE(crash_table_keeps_16_newest),
    POS_CASE(crash_table_blob),
    POS_CASE(resume_records_only_auto_soft_or_off_sleep),
    POS_CASE(resume_erased_before_anything_starts),
    POS_CASE(link_launch_every_answer),
    POS_CASE(link_stop_and_enable_every_answer),
    POS_CASE(link_launch_stop_busy_during_update),
    POS_CASE(resume_launch_after_erase_and_silent_refusals),
};

const PosTestSuite pos_svc_suite_guard = POS_SUITE("guard", k_cases);
