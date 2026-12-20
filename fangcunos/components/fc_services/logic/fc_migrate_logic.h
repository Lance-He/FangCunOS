/*
 * fc_migrate_logic: the pure parts of the one-time PicoOS -> FangCunOS data
 * migration (FangCunOS 0.6.0, the rename of 2026-12-20). No ESP-IDF here;
 * host-tested in test_host/fc_migrate_test.c.
 *
 * The old names appear in this module on purpose: it is the only place that
 * still has to know them.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// NVS namespace names are at most 15 characters (NVS_NS_NAME_MAX_SIZE - 1).
#define FC_MIGRATE_NVS_NAME_MAX 15

#define FC_MIGRATE_CARD_OLD_ROOT "/sdcard/PicoOS"
#define FC_MIGRATE_CARD_NEW_ROOT "/sdcard/FangCun"
#define FC_MIGRATE_OLD_ID_PREFIX "com.picoos."
#define FC_MIGRATE_NEW_ID_PREFIX "com.fangcun."

typedef struct {
    const char* old_ns;   ///< namespace written by PicoOS <= 0.5.0
    const char* new_ns;   ///< namespace FangCunOS reads and writes
} FcMigrateNvsPair;

/// The namespaces to copy, old -> new. `count` receives the number of pairs.
const FcMigrateNvsPair* fc_migrate_nvs_pairs(size_t* count);

/// Namespace of the completion marks: one u8 key per pair, named after the old
/// namespace ("picoos_cfg", ...). A pair with a mark is never looked at again.
#define FC_MIGRATE_MARK_NS "fangcun_mig"

/// What the migration of one pair needs from NVS. Every function returns true on
/// success. `ctx` is passed through.
typedef struct {
    /// Whether the pair's completion mark is set.
    bool (*is_marked)(void* ctx, const FcMigrateNvsPair* pair);
    /// Calls visit(run, key, type) for every entry of pair->old_ns, stopping early
    /// when visit returns false. A missing or empty old namespace is a success with
    /// no visits; false only when the old namespace could not be read.
    bool (*for_each_old)(void* ctx, const FcMigrateNvsPair* pair,
                         bool (*visit)(void* run, const char* key, int type), void* run);
    /// Whether `key` already exists in pair->new_ns.
    bool (*exists_in_new)(void* ctx, const FcMigrateNvsPair* pair, const char* key);
    /// Copies one entry old -> new (read old, write new; the old one stays).
    bool (*copy)(void* ctx, const FcMigrateNvsPair* pair, const char* key, int type);
    /// Commits pair->new_ns.
    bool (*commit_new)(void* ctx, const FcMigrateNvsPair* pair);
    /// Sets and commits the completion mark.
    bool (*set_mark)(void* ctx, const FcMigrateNvsPair* pair);
} FcMigrateNvsOps;

typedef struct {
    bool skipped;   ///< the mark was already set: nothing was read
    int copied;     ///< entries copied into the new namespace
    int kept;       ///< entries the new namespace already had (FangCunOS's value wins)
    int failed;     ///< copies, reads or the commit that failed: no mark, retried next boot
    bool marked;    ///< the mark was written in this run
} FcMigrateNvsResult;

/// Power-loss safe migration of one pair: skipped when marked; otherwise copies
/// only the keys the new namespace lacks, commits, and sets the mark only when
/// nothing failed. A retry after a power cut copies just what is still missing.
FcMigrateNvsResult fc_migrate_nvs_pair(const FcMigrateNvsOps* ops, void* ctx, const FcMigrateNvsPair* pair);

/// What to do with one entry of the old card root (or of one of its shared
/// sub-directories) given whether an entry of the same name exists in the new root.
typedef enum {
    FcMigrateMove = 0,      ///< not in the new root: rename it over
    FcMigrateDescend = 1,   ///< a directory on both sides that is merged one level down
    FcMigrateKeep = 2,      ///< exists on both sides: leave the old one where it is
} FcMigrateAction;

/// `depth` 0: an entry directly under the old root; 1: an entry one level down.
/// Only directories at depth 0 are merged one level down; nothing is ever overwritten.
FcMigrateAction fc_migrate_card_action(bool is_dir, bool exists_in_new, int depth);

/// App data directory name of the old system -> the new one:
/// "com.picoos.sketch" -> "com.fangcun.sketch". False (out untouched) when `name`
/// does not start with the old prefix, has nothing after it, or does not fit `n`.
bool fc_migrate_data_dir_name(const char* name, char* out, size_t n);

#ifdef __cplusplus
}
#endif
