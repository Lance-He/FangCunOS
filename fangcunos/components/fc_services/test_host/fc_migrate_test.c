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

static const FcTestCase k_cases[] = {
    FC_CASE(nvs_pairs_cover_the_four_namespaces),
    FC_CASE(card_action_never_overwrites),
    FC_CASE(card_roots),
    FC_CASE(data_dir_name),
};

FC_SUITE(migrate, k_cases);
