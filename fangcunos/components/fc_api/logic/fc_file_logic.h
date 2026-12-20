/*
 * fc_file_logic: the pure parts of the app file API (API 0.4, M5 spec §3):
 * path rules, the three roots and their permissions, open flags, errno mapping
 * and the handle table. No ESP-IDF, no file system calls; host-tested.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fc_api.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FcFileRootData = 0,    ///< "name.txt": <data_root>/<app id>/
    FcFileRootApp,         ///< "app:name.png": <apps_root>/<app dir>/, read only
    FcFileRootShared,      ///< "shared:book.txt": <shared_root>/, needs files.shared
} FcFileRoot;

/// Split `path` into its root and the part after the prefix, checking every rule of
/// spec §3.2. `allow_empty`: "" (or a bare prefix) names the root itself.
/// FcFileOk, FcFileErrArg (NULL), or FcFileErrPath.
int fc_file_path_parse(const char* path, bool allow_empty, FcFileRoot* root, const char** rel);

/// Who is asking: the running app and where its roots are.
typedef struct {
    const char* data_root;     ///< "/sdcard/FangCun/data"
    const char* apps_root;     ///< "/sdcard/FangCun/apps"
    const char* shared_root;   ///< "/sdcard/FangCun/shared"
    const char* app_id;        ///< manifest id (data directory name)
    const char* app_dir;       ///< install directory name
    uint32_t perms;            ///< FC_FILE_PERM_* bits
} FcFileEnv;

#define FC_FILE_PERM_SHARED 0x01u  ///< same bit as FC_APP_PERM_FILES_SHARED

/// Bytes enough for any resolved path.
#define FC_FILE_FULL_MAX 256

typedef struct {
    FcFileRoot root;
    char full[FC_FILE_FULL_MAX];  ///< absolute path on the card
    size_t base_len;               ///< length of the root directory part of `full`
    bool is_root;                  ///< the path named the root itself
} FcFileTarget;

/// Parse and resolve `path` for an access (`write`: anything that changes the card).
/// FcFileErrArg (NULL, no app / bad app id or dir), FcFileErrPath, FcFileErrDenied
/// (write to "app:", or "shared:" without the permission), else FcFileOk.
int fc_file_resolve(const FcFileEnv* env, const char* path, bool allow_empty, bool write, FcFileTarget* out);

/// Open flags -> POSIX open() flags. `need_exist`: the file must already exist
/// (WRITE without CREATE: FatFs would otherwise create it for TRUNC / APPEND).
/// `append` is done by the caller (seek to the end before each write).
/// FcFileOk or FcFileErrArg.
int fc_file_open_flags(uint32_t flags, int* oflags, bool* need_exist);
/// Whether `flags` (as given to open) allow reading / writing.
bool fc_file_can_read(uint32_t flags);
bool fc_file_can_write(uint32_t flags);

/// errno after a failed file system call -> FcFileErr (never FcFileErrNoCard;
/// the caller checks the card).
int fc_file_err_from_errno(int err);

/// Size check for read / write: FcFileOk or FcFileErrArg.
int fc_file_io_check(const void* buf, uint32_t size);
/// Whether a write of `size` bytes at `pos` keeps the file within 2 GB.
bool fc_file_write_fits(int64_t pos, uint32_t size);
/// New position for seek, or -1 if it would be negative or past 2 GB - 1.
int64_t fc_file_seek_target(int64_t cur, int64_t end, int32_t offset, int whence);

/// Whether a directory entry name is listed (not "." / "..", 1..63 bytes).
bool fc_file_entry_listed(const char* name);

/* ---- handle table: 4 files + 1 directory ----
 * A handle is (generation << 3) | slot, slot 0..3 for files and 4 for the directory,
 * so a handle kept after close no longer matches once the slot is reused. */

#define FC_FILE_FILES_MAX 4

typedef struct {
    bool used;
    int fd;
    uint32_t flags;
    uint32_t gen;
} FcFileSlot;

typedef struct {
    FcFileSlot file[FC_FILE_FILES_MAX];
    bool dir_used;
    void* dir;          ///< DIR* on the device
    uint32_t dir_gen;
    uint32_t next_gen;
} FcFileTable;

void fc_file_table_init(FcFileTable* t);
/// Take a file slot for `fd`: handle >= 0, or FcFileErrTooMany.
int fc_file_table_add(FcFileTable* t, int fd, uint32_t flags);
/// The slot of a file handle, or NULL.
FcFileSlot* fc_file_table_get(FcFileTable* t, int handle);
/// Release a file handle; returns its fd, or -1 for a bad handle.
int fc_file_table_remove(FcFileTable* t, int handle);
/// Whether the directory slot is free.
bool fc_file_table_dir_free(const FcFileTable* t);
/// Take the directory slot: handle >= 0, or FcFileErrTooMany.
int fc_file_table_add_dir(FcFileTable* t, void* dir);
/// The directory of a directory handle, or NULL.
void* fc_file_table_get_dir(FcFileTable* t, int handle);
/// Release a directory handle; returns the directory, or NULL for a bad handle.
void* fc_file_table_remove_dir(FcFileTable* t, int handle);
/// Close everything still open through the callbacks; returns how many were closed.
int fc_file_table_close_all(FcFileTable* t, void (*close_fd)(int fd), void (*close_dir)(void* dir));

#ifdef __cplusplus
}
#endif
