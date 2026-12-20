#include "fc_migrate_logic.h"

#include <string.h>

static const FcMigrateNvsPair k_pairs[] = {
    { "picoos_cfg", "fangcun_cfg" },     // settings (fc_settings.c)
    { "picoos_net", "fangcun_net" },     // saved Wi-Fi networks (fc_net.c)
    { "picoos_apps", "fangcun_apps" },   // crash table, resume record (fc_app_ctl.c)
    { "picoos_link", "fangcun_link" },   // paired computers (fc_link.c)
};

const FcMigrateNvsPair* fc_migrate_nvs_pairs(size_t* count) {
    if (count != NULL) *count = sizeof(k_pairs) / sizeof(k_pairs[0]);
    return k_pairs;
}

FcMigrateAction fc_migrate_card_action(bool is_dir, bool exists_in_new, int depth) {
    if (!exists_in_new) return FcMigrateMove;
    if (is_dir && depth == 0) return FcMigrateDescend;
    return FcMigrateKeep;
}

bool fc_migrate_data_dir_name(const char* name, char* out, size_t n) {
    if (name == NULL || out == NULL) return false;
    const size_t old_len = strlen(FC_MIGRATE_OLD_ID_PREFIX);
    const size_t new_len = strlen(FC_MIGRATE_NEW_ID_PREFIX);
    if (strncmp(name, FC_MIGRATE_OLD_ID_PREFIX, old_len) != 0) return false;
    const char* rest = name + old_len;
    const size_t rest_len = strlen(rest);
    if (rest_len == 0 || new_len + rest_len + 1 > n) return false;
    memcpy(out, FC_MIGRATE_NEW_ID_PREFIX, new_len);
    memcpy(out + new_len, rest, rest_len + 1);
    return true;
}
