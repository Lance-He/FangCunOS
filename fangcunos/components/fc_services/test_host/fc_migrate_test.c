/*
 * Host tests of the one-time PicoOS -> FangCunOS migration logic.
 */
#include <string.h>

#include "fc_migrate_logic.h"
#include "fc_test.h"

FC_TEST(nvs_pairs_cover_the_four_namespaces) {
    size_t n = 0;
    const FcMigrateNvsPair* p = fc_migrate_nvs_pairs(&n);
    FC_REQUIRE(p != NULL);
    FC_EXPECT_EQ_INT(n, 4);
    static const char* const k_suffix[] = { "cfg", "net", "apps", "link" };
    for (size_t i = 0; i < n; i++) {
        FC_EXPECT(strlen(p[i].old_ns) <= FC_MIGRATE_NVS_NAME_MAX);
        FC_EXPECT(strlen(p[i].new_ns) <= FC_MIGRATE_NVS_NAME_MAX);
        FC_EXPECT(strncmp(p[i].old_ns, "picoos_", 7) == 0);
        FC_EXPECT(strncmp(p[i].new_ns, "fangcun_", 8) == 0);
        FC_EXPECT(strcmp(p[i].old_ns + 7, k_suffix[i]) == 0);
        FC_EXPECT(strcmp(p[i].new_ns + 8, k_suffix[i]) == 0);   // same data, new name
        FC_EXPECT(strcmp(p[i].old_ns, p[i].new_ns) != 0);
    }
    FC_EXPECT(fc_migrate_nvs_pairs(NULL) == p);
}

FC_TEST(card_action_never_overwrites) {
    // Not in the new root: move it, whatever it is and wherever it is.
    FC_EXPECT_EQ_INT(fc_migrate_card_action(true, false, 0), FcMigrateMove);
    FC_EXPECT_EQ_INT(fc_migrate_card_action(false, false, 0), FcMigrateMove);
    FC_EXPECT_EQ_INT(fc_migrate_card_action(true, false, 1), FcMigrateMove);
    FC_EXPECT_EQ_INT(fc_migrate_card_action(false, false, 1), FcMigrateMove);
    // On both sides: only a top-level directory is merged, one level down.
    FC_EXPECT_EQ_INT(fc_migrate_card_action(true, true, 0), FcMigrateDescend);
    FC_EXPECT_EQ_INT(fc_migrate_card_action(false, true, 0), FcMigrateKeep);
    FC_EXPECT_EQ_INT(fc_migrate_card_action(true, true, 1), FcMigrateKeep);
    FC_EXPECT_EQ_INT(fc_migrate_card_action(false, true, 1), FcMigrateKeep);
}

FC_TEST(card_roots) {
    FC_EXPECT(strcmp(FC_MIGRATE_CARD_OLD_ROOT, "/sdcard/PicoOS") == 0);
    FC_EXPECT(strcmp(FC_MIGRATE_CARD_NEW_ROOT, "/sdcard/FangCun") == 0);
}

FC_TEST(data_dir_name) {
    char out[32];
    FC_EXPECT(fc_migrate_data_dir_name("com.picoos.sketch", out, sizeof(out)));
    FC_EXPECT(strcmp(out, "com.fangcun.sketch") == 0);
    FC_EXPECT(fc_migrate_data_dir_name("com.picoos.a", out, sizeof(out)));
    FC_EXPECT(strcmp(out, "com.fangcun.a") == 0);

    strcpy(out, "untouched");
    FC_EXPECT(!fc_migrate_data_dir_name("com.picoos.", out, sizeof(out)));       // nothing after the prefix
    FC_EXPECT(!fc_migrate_data_dir_name("com.picoos", out, sizeof(out)));
    FC_EXPECT(!fc_migrate_data_dir_name("com.fangcun.sketch", out, sizeof(out)));  // already new
    FC_EXPECT(!fc_migrate_data_dir_name("org.other.app", out, sizeof(out)));
    FC_EXPECT(!fc_migrate_data_dir_name("xcom.picoos.sketch", out, sizeof(out)));
    FC_EXPECT(!fc_migrate_data_dir_name("Com.Picoos.sketch", out, sizeof(out)));   // case matters
    FC_EXPECT(!fc_migrate_data_dir_name("", out, sizeof(out)));
    FC_EXPECT(!fc_migrate_data_dir_name(NULL, out, sizeof(out)));
    FC_EXPECT(!fc_migrate_data_dir_name("com.picoos.sketch", NULL, 32));
    FC_EXPECT(strcmp(out, "untouched") == 0);

    // The new name is one character longer: exact fit, then one byte short.
    char tight[19];   // strlen("com.fangcun.sketch") == 18
    FC_EXPECT(fc_migrate_data_dir_name("com.picoos.sketch", tight, sizeof(tight)));
    FC_EXPECT(strcmp(tight, "com.fangcun.sketch") == 0);
    char small[18];
    strcpy(small, "keep");
    FC_EXPECT(!fc_migrate_data_dir_name("com.picoos.sketch", small, sizeof(small)));
    FC_EXPECT(strcmp(small, "keep") == 0);
}

/* ---- Power-loss safe NVS pair migration, against a fake NVS ---- */

#define FK_MAX 8

typedef struct {
    const char* old_keys[FK_MAX];
    int old_n;
    bool old_unreadable;
    const char* new_keys[FK_MAX];   // the new namespace; copies append here
    int new_n;
    const char* fail_copy;          // this key's copy fails
    bool fail_commit;
    bool fail_mark;
    bool marked;
    int commits, mark_writes, copies, reads;
} FakeNvs;

static bool fk_has_new(const FakeNvs* f, const char* key) {
    for (int i = 0; i < f->new_n; i++) {
        if (strcmp(f->new_keys[i], key) == 0) return true;
    }
    return false;
}

static bool fk_is_marked(void* ctx, const FcMigrateNvsPair* p) { (void)p; return ((FakeNvs*)ctx)->marked; }

static bool fk_for_each_old(void* ctx, const FcMigrateNvsPair* p, bool (*visit)(void*, const char*, int), void* run) {
    (void)p;
    FakeNvs* f = ctx;
    f->reads++;
    if (f->old_unreadable) return false;
    for (int i = 0; i < f->old_n; i++) {
        if (!visit(run, f->old_keys[i], 0x21)) break;
    }
    return true;
}

static bool fk_exists(void* ctx, const FcMigrateNvsPair* p, const char* key) { (void)p; return fk_has_new(ctx, key); }

static bool fk_copy(void* ctx, const FcMigrateNvsPair* p, const char* key, int type) {
    (void)p;
    (void)type;
    FakeNvs* f = ctx;
    f->copies++;
    if (f->fail_copy != NULL && strcmp(f->fail_copy, key) == 0) return false;
    if (f->new_n >= FK_MAX) return false;
    f->new_keys[f->new_n++] = key;
    return true;
}

static bool fk_commit(void* ctx, const FcMigrateNvsPair* p) {
    (void)p;
    FakeNvs* f = ctx;
    f->commits++;
    return !f->fail_commit;
}

static bool fk_set_mark(void* ctx, const FcMigrateNvsPair* p) {
    (void)p;
    FakeNvs* f = ctx;
    f->mark_writes++;
    if (f->fail_mark) return false;
    f->marked = true;
    return true;
}

static const FcMigrateNvsOps k_fake_ops = { fk_is_marked, fk_for_each_old, fk_exists, fk_copy, fk_commit, fk_set_mark };
static const FcMigrateNvsPair k_pair = { "picoos_net", "fangcun_net" };

FC_TEST(nvs_marked_pair_is_skipped) {
    FakeNvs f = { .old_keys = { "ssid", "pass" }, .old_n = 2, .marked = true };
    const FcMigrateNvsResult r = fc_migrate_nvs_pair(&k_fake_ops, &f, &k_pair);
    FC_EXPECT(r.skipped);
    FC_EXPECT(!r.marked);
    FC_EXPECT_EQ_INT(f.reads, 0);
    FC_EXPECT_EQ_INT(f.copies, 0);
    FC_EXPECT_EQ_INT(f.mark_writes, 0);
}

FC_TEST(nvs_copies_only_missing_keys_then_marks) {
    // FangCunOS already wrote "order": its value wins, only the rest is copied.
    FakeNvs f = { .old_keys = { "ssid", "pass", "order" }, .old_n = 3, .new_keys = { "order" }, .new_n = 1 };
    const FcMigrateNvsResult r = fc_migrate_nvs_pair(&k_fake_ops, &f, &k_pair);
    FC_EXPECT(!r.skipped);
    FC_EXPECT_EQ_INT(r.copied, 2);
    FC_EXPECT_EQ_INT(r.kept, 1);
    FC_EXPECT_EQ_INT(r.failed, 0);
    FC_EXPECT_EQ_INT(f.copies, 2);       // "order" was never copied over
    FC_EXPECT_EQ_INT(f.commits, 1);
    FC_EXPECT(r.marked);
    FC_EXPECT(f.marked);
    // Next boot: marked, nothing read.
    const FcMigrateNvsResult again = fc_migrate_nvs_pair(&k_fake_ops, &f, &k_pair);
    FC_EXPECT(again.skipped);
    FC_EXPECT_EQ_INT(f.reads, 1);
}

FC_TEST(nvs_failed_copy_sets_no_mark_and_retry_completes) {
    FakeNvs f = { .old_keys = { "ssid", "pass", "order" }, .old_n = 3, .fail_copy = "pass" };
    FcMigrateNvsResult r = fc_migrate_nvs_pair(&k_fake_ops, &f, &k_pair);
    FC_EXPECT_EQ_INT(r.copied, 2);
    FC_EXPECT_EQ_INT(r.failed, 1);
    FC_EXPECT(!r.marked);
    FC_EXPECT(!f.marked);
    FC_EXPECT_EQ_INT(f.commits, 0);      // nothing committed on purpose; written keys stay anyway
    FC_EXPECT_EQ_INT(f.mark_writes, 0);
    // Next boot (as after a power cut): only the missing key is copied.
    f.fail_copy = NULL;
    f.copies = 0;
    r = fc_migrate_nvs_pair(&k_fake_ops, &f, &k_pair);
    FC_EXPECT_EQ_INT(r.copied, 1);
    FC_EXPECT_EQ_INT(r.kept, 2);
    FC_EXPECT_EQ_INT(f.copies, 1);
    FC_EXPECT_EQ_INT(r.failed, 0);
    FC_EXPECT(r.marked);
    FC_EXPECT_EQ_INT(f.new_n, 3);
}

FC_TEST(nvs_empty_or_missing_old_namespace_is_marked) {
    FakeNvs f = { .old_n = 0 };
    const FcMigrateNvsResult r = fc_migrate_nvs_pair(&k_fake_ops, &f, &k_pair);
    FC_EXPECT_EQ_INT(r.copied, 0);
    FC_EXPECT_EQ_INT(r.failed, 0);
    FC_EXPECT_EQ_INT(f.commits, 0);      // nothing to commit
    FC_EXPECT(r.marked);
    FC_EXPECT(f.marked);
}

FC_TEST(nvs_unreadable_commit_or_mark_failure) {
    FakeNvs bad = { .old_unreadable = true };
    FcMigrateNvsResult r = fc_migrate_nvs_pair(&k_fake_ops, &bad, &k_pair);
    FC_EXPECT_EQ_INT(r.failed, 1);
    FC_EXPECT(!r.marked);
    FC_EXPECT_EQ_INT(bad.mark_writes, 0);

    FakeNvs commit = { .old_keys = { "ssid" }, .old_n = 1, .fail_commit = true };
    r = fc_migrate_nvs_pair(&k_fake_ops, &commit, &k_pair);
    FC_EXPECT_EQ_INT(r.copied, 1);
    FC_EXPECT_EQ_INT(r.failed, 1);
    FC_EXPECT(!r.marked);
    FC_EXPECT_EQ_INT(commit.mark_writes, 0);

    FakeNvs mark = { .old_keys = { "ssid" }, .old_n = 1, .fail_mark = true };
    r = fc_migrate_nvs_pair(&k_fake_ops, &mark, &k_pair);
    FC_EXPECT_EQ_INT(r.failed, 0);
    FC_EXPECT(!r.marked);                // retried next boot: copies nothing, tries the mark again
    mark.fail_mark = false;
    r = fc_migrate_nvs_pair(&k_fake_ops, &mark, &k_pair);
    FC_EXPECT_EQ_INT(r.copied, 0);
    FC_EXPECT_EQ_INT(r.kept, 1);
    FC_EXPECT(r.marked);

    r = fc_migrate_nvs_pair(NULL, &mark, &k_pair);
    FC_EXPECT_EQ_INT(r.failed, 1);
    FC_EXPECT(!r.marked);
}

FC_TEST(nvs_mark_names_fit) {
    size_t n = 0;
    const FcMigrateNvsPair* p = fc_migrate_nvs_pairs(&n);
    FC_EXPECT(strlen(FC_MIGRATE_MARK_NS) <= FC_MIGRATE_NVS_NAME_MAX);
    for (size_t i = 0; i < n; i++) {
        FC_EXPECT(strlen(p[i].old_ns) <= 15);   // NVS key names: at most 15 characters
        FC_EXPECT(strcmp(p[i].new_ns, FC_MIGRATE_MARK_NS) != 0);
    }
}

static const FcTestCase k_cases[] = {
    FC_CASE(nvs_pairs_cover_the_four_namespaces),
    FC_CASE(card_action_never_overwrites),
    FC_CASE(card_roots),
    FC_CASE(data_dir_name),
    FC_CASE(nvs_marked_pair_is_skipped),
    FC_CASE(nvs_copies_only_missing_keys_then_marks),
    FC_CASE(nvs_failed_copy_sets_no_mark_and_retry_completes),
    FC_CASE(nvs_empty_or_missing_old_namespace_is_marked),
    FC_CASE(nvs_unreadable_commit_or_mark_failure),
    FC_CASE(nvs_mark_names_fit),
};

const FcTestSuite fc_svc_suite_migrate = FC_SUITE("migrate", k_cases);
