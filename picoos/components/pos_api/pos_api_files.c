/*
 * pos_api files: pos_file_* / pos_dir_* for apps (API 0.4, M5 spec §3).
 *
 * The rules (paths, roots, permissions, flags, handles) live in
 * logic/pos_file_logic.c and are host-tested; this file does the file system
 * calls through ESP-IDF's VFS (FatFs on the TF card).
 *
 * Called from the app thread only (spec §3.3), so there is no lock. The state
 * (handle table and path buffers, ~1 KB) is one PSRAM allocation made on first use,
 * to keep it off the app's stack and out of internal RAM.
 * pos_api_files_close_all() runs on the loader's thread after the app has ended.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "pos_api.h"
#include "pos_api_sys.h"
#include "pos_file_logic.h"
#include "pos_services.h"
#include "pos_services_app.h"

static const char* TAG = "picoos";

#define CARD_MOUNT "/sdcard"

_Static_assert(POS_FILE_PERM_SHARED == POS_APP_PERM_FILES_SHARED, "permission bit");

typedef struct {
    PosFileTable table;
    PosFileTarget a;                       ///< scratch: the path of the current call
    PosFileTarget b;                       ///< scratch: rename target
    char dir_path[POS_FILE_FULL_MAX];      ///< the open directory (to stat its entries)
    char entry_path[POS_FILE_FULL_MAX + 64];  ///< dir_path + "/" + a name of <= 63 bytes
} FilesState;

static FilesState* s_files;

static FilesState* state(void) {
    if (s_files == NULL) {
        FilesState* s = heap_caps_calloc(1, sizeof(FilesState), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s == NULL) return NULL;
        pos_file_table_init(&s->table);
        s_files = s;
    }
    return s_files;
}

static bool card_ok(void) {
    PosSysStatus st;
    pos_sys_status(&st);
    return st.card_present && st.card_mounted;
}

/* errno of a failed call -> PosFileErr; a vanished card wins. */
static int fs_err(int err) { return card_ok() ? pos_file_err_from_errno(err) : PosFileErrNoCard; }

static PosFileEnv env(void) {
    PosFileEnv e = { POS_APP_DATA_ROOT, "/sdcard/PicoOS/apps", POS_APP_SHARED_ROOT, pos_svc_app_id(),
                     pos_svc_app_dir(), 0 };
    if ((pos_svc_app_perms() & POS_APP_PERM_FILES_SHARED) != 0) e.perms |= POS_FILE_PERM_SHARED;
    return e;
}

/* Resolve `path` into `t` and check the card. */
static int prepare(const char* path, bool allow_empty, bool write, PosFileTarget* t) {
    const PosFileEnv e = env();
    const int err = pos_file_resolve(&e, path, allow_empty, write, t);
    if (err != PosFileOk) return err;
    return card_ok() ? PosFileOk : PosFileErrNoCard;
}

static int stat_of(const char* p, struct stat* st) { return stat(p, st) == 0 ? 0 : errno; }

/* Create the root directory of `t` (data/<id> or shared) and its parents under the
 * card mount. The install directory ("app:") is never created. */
static int ensure_root(const PosFileTarget* t) {
    if (t->root == PosFileRootApp) return PosFileOk;
    char p[POS_FILE_FULL_MAX];
    if (t->base_len >= sizeof(p)) return PosFileErrPath;
    memcpy(p, t->full, t->base_len);
    p[t->base_len] = '\0';
    struct stat st;
    if (stat(p, &st) == 0) return S_ISDIR(st.st_mode) ? PosFileOk : PosFileErrIo;
    for (size_t i = strlen(CARD_MOUNT) + 1; i <= t->base_len; i++) {
        if (p[i] != '/' && p[i] != '\0') continue;
        const char c = p[i];
        p[i] = '\0';
        if (stat(p, &st) != 0 && mkdir(p, 0775) != 0 && errno != EEXIST) {
            const int e = errno;
            p[i] = c;
            return fs_err(e);
        }
        p[i] = c;
    }
    return PosFileOk;
}

/* ---- files ---- */

int pos_file_open(const char* path, uint32_t flags) {
    FilesState* s = state();
    if (s == NULL) return PosFileErrIo;
    int oflags = 0;
    bool need_exist = false;
    int err = pos_file_open_flags(flags, &oflags, &need_exist);
    if (err != PosFileOk) return err;
    const bool write = pos_file_can_write(flags);
    err = prepare(path, false, write, &s->a);
    if (err != PosFileOk) return err;
    bool free_slot = false;
    for (int i = 0; i < POS_FILE_FILES_MAX; i++) free_slot |= !s->table.file[i].used;
    if (!free_slot) return PosFileErrTooMany;
    if (write && (err = ensure_root(&s->a)) != PosFileOk) return err;
    struct stat st;
    const int se = stat_of(s->a.full, &st);
    if (se == 0 && S_ISDIR(st.st_mode)) return PosFileErrIo;  // a directory is not a file
    if (se != 0 && (need_exist || !write)) return fs_err(se);
    const int fd = open(s->a.full, oflags, 0666);
    if (fd < 0) return fs_err(errno);
    const int h = pos_file_table_add(&s->table, fd, flags);
    if (h < 0) close(fd);
    return h;
}

int pos_file_close(int file) {
    FilesState* s = state();
    if (s == NULL) return PosFileErrArg;
    const int fd = pos_file_table_remove(&s->table, file);
    if (fd < 0) return PosFileErrArg;
    return close(fd) == 0 ? PosFileOk : fs_err(errno);
}

int pos_file_read(int file, void* buf, uint32_t size) {
    FilesState* s = state();
    PosFileSlot* f = s != NULL ? pos_file_table_get(&s->table, file) : NULL;
    if (f == NULL || !pos_file_can_read(f->flags)) return PosFileErrArg;
    int err = pos_file_io_check(buf, size);
    if (err != PosFileOk) return err;
    if (size == 0) return 0;
    const ssize_t n = read(f->fd, buf, size);
    return n >= 0 ? (int)n : fs_err(errno);
}

int pos_file_write(int file, const void* buf, uint32_t size) {
    FilesState* s = state();
    PosFileSlot* f = s != NULL ? pos_file_table_get(&s->table, file) : NULL;
    if (f == NULL || !pos_file_can_write(f->flags)) return PosFileErrArg;
    int err = pos_file_io_check(buf, size);
    if (err != PosFileOk) return err;
    if (size == 0) return 0;
    const off_t pos = (f->flags & POS_FILE_APPEND) ? lseek(f->fd, 0, SEEK_END) : lseek(f->fd, 0, SEEK_CUR);
    if (pos < 0) return fs_err(errno);
    if (!pos_file_write_fits((int64_t)pos, size)) return PosFileErrNoSpace;  // files stay below 2 GB
    uint32_t done = 0;
    while (done < size) {
        const ssize_t n = write(f->fd, (const uint8_t*)buf + done, size - done);
        if (n > 0) {
            done += (uint32_t)n;
            continue;
        }
        const int e = n < 0 ? errno : ENOSPC;  // 0 bytes written: the card is full
        if (done > 0 && e == ENOSPC) break;
        return fs_err(e);
    }
    return (int)done;
}

int pos_file_seek(int file, int32_t offset, int whence) {
    FilesState* s = state();
    PosFileSlot* f = s != NULL ? pos_file_table_get(&s->table, file) : NULL;
    if (f == NULL) return PosFileErrArg;
    const off_t cur = lseek(f->fd, 0, SEEK_CUR);
    struct stat st;
    if (cur < 0 || fstat(f->fd, &st) != 0) return fs_err(errno);
    const int64_t target = pos_file_seek_target((int64_t)cur, (int64_t)st.st_size, offset, whence);
    if (target < 0) return PosFileErrArg;
    const off_t r = lseek(f->fd, (off_t)target, SEEK_SET);
    return r >= 0 ? (int)r : fs_err(errno);
}

int pos_file_sync(int file) {
    FilesState* s = state();
    PosFileSlot* f = s != NULL ? pos_file_table_get(&s->table, file) : NULL;
    if (f == NULL) return PosFileErrArg;
    return fsync(f->fd) == 0 ? PosFileOk : fs_err(errno);
}

int pos_file_stat(const char* path, PosFileStat* out) {
    FilesState* s = state();
    if (s == NULL) return PosFileErrIo;
    if (out == NULL) return PosFileErrArg;
    const int err = prepare(path, true, false, &s->a);
    if (err != PosFileOk) return err;
    memset(out, 0, sizeof(*out));
    struct stat st;
    const int se = stat_of(s->a.full, &st);
    if (se != 0) {
        // The data / shared root exists for the app even before its first file.
        if (s->a.is_root && s->a.root != PosFileRootApp && se == ENOENT) {
            out->is_dir = 1;
            return PosFileOk;
        }
        return fs_err(se);
    }
    out->is_dir = S_ISDIR(st.st_mode) ? 1 : 0;
    out->size = out->is_dir ? 0u : (uint32_t)st.st_size;
    out->mtime = st.st_mtime > 0 ? (uint32_t)st.st_mtime : 0u;  // FatFs keeps local time
    return PosFileOk;
}

static int dir_empty(const char* p) {
    DIR* d = opendir(p);
    if (d == NULL) return fs_err(errno);
    int r = 1;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0) {
            r = 0;
            break;
        }
    }
    closedir(d);
    return r;
}

int pos_file_remove(const char* path) {
    FilesState* s = state();
    if (s == NULL) return PosFileErrIo;
    const int err = prepare(path, false, true, &s->a);
    if (err != PosFileOk) return err;
    struct stat st;
    const int se = stat_of(s->a.full, &st);
    if (se != 0) return fs_err(se);
    if (S_ISDIR(st.st_mode)) {
        const int empty = dir_empty(s->a.full);
        if (empty < 0) return empty;
        if (empty == 0) return PosFileErrExists;
        return rmdir(s->a.full) == 0 ? PosFileOk : fs_err(errno);
    }
    return unlink(s->a.full) == 0 ? PosFileOk : fs_err(errno);
}

int pos_file_rename(const char* from, const char* to) {
    FilesState* s = state();
    if (s == NULL) return PosFileErrIo;
    PosFileRoot ra, rb;
    int err = pos_file_path_parse(from, false, &ra, NULL);
    if (err == PosFileOk) err = pos_file_path_parse(to, false, &rb, NULL);
    if (err != PosFileOk) return err;
    if (ra != rb) return PosFileErrPath;  // inside one root only
    err = prepare(from, false, true, &s->a);
    if (err == PosFileOk) err = prepare(to, false, true, &s->b);
    if (err != PosFileOk) return err;
    struct stat st;
    const int se = stat_of(s->a.full, &st);
    if (se != 0) return fs_err(se);
    if (stat(s->b.full, &st) == 0) return PosFileErrExists;
    return rename(s->a.full, s->b.full) == 0 ? PosFileOk : fs_err(errno);
}

int pos_file_mkdir(const char* path) {
    FilesState* s = state();
    if (s == NULL) return PosFileErrIo;
    int err = prepare(path, false, true, &s->a);
    if (err != PosFileOk) return err;
    if ((err = ensure_root(&s->a)) != PosFileOk) return err;
    struct stat st;
    if (stat(s->a.full, &st) == 0) return PosFileErrExists;
    return mkdir(s->a.full, 0775) == 0 ? PosFileOk : fs_err(errno);
}

/* ---- directories ---- */

int pos_dir_open(const char* path) {
    FilesState* s = state();
    if (s == NULL) return PosFileErrIo;
    int err = prepare(path, true, false, &s->a);
    if (err != PosFileOk) return err;
    if (!pos_file_table_dir_free(&s->table)) return PosFileErrTooMany;
    if (s->a.is_root && (err = ensure_root(&s->a)) != PosFileOk) return err;
    DIR* d = opendir(s->a.full);
    if (d == NULL) return fs_err(errno);
    const int h = pos_file_table_add_dir(&s->table, d);
    if (h < 0) {
        closedir(d);
        return h;
    }
    memcpy(s->dir_path, s->a.full, sizeof(s->dir_path));
    return h;
}

int pos_dir_next(int dir, PosDirEntry* out) {
    FilesState* s = state();
    DIR* d = s != NULL ? (DIR*)pos_file_table_get_dir(&s->table, dir) : NULL;
    if (d == NULL || out == NULL) return PosFileErrArg;
    for (;;) {
        errno = 0;
        struct dirent* e = readdir(d);
        if (e == NULL) return errno == 0 ? 0 : fs_err(errno);
        if (!pos_file_entry_listed(e->d_name)) continue;  // ".", "..", names over 63 bytes
        // Listed names are 1..63 bytes, so they fit the entry and the path buffer.
        const size_t name_len = strlen(e->d_name);
        const size_t dir_len = strlen(s->dir_path);
        memset(out, 0, sizeof(*out));
        memcpy(out->name, e->d_name, name_len);
        memcpy(s->entry_path, s->dir_path, dir_len);
        s->entry_path[dir_len] = '/';
        memcpy(s->entry_path + dir_len + 1, e->d_name, name_len + 1);
        struct stat st;
        if (stat(s->entry_path, &st) == 0) {
            out->is_dir = S_ISDIR(st.st_mode) ? 1 : 0;
            out->size = out->is_dir ? 0u : (uint32_t)st.st_size;
        } else {
            out->is_dir = e->d_type == DT_DIR ? 1 : 0;
        }
        return 1;
    }
}

int pos_dir_close(int dir) {
    FilesState* s = state();
    DIR* d = s != NULL ? (DIR*)pos_file_table_remove_dir(&s->table, dir) : NULL;
    if (d == NULL) return PosFileErrArg;
    return closedir(d) == 0 ? PosFileOk : fs_err(errno);
}

int pos_file_free_kb(uint32_t* out) {
    if (out == NULL) return PosFileErrArg;
    if (!card_ok()) return PosFileErrNoCard;
    uint64_t total = 0, free_bytes = 0;
    if (esp_vfs_fat_info(CARD_MOUNT, &total, &free_bytes) != ESP_OK) return fs_err(EIO);
    const uint64_t kb = free_bytes / 1024u;
    *out = kb > UINT32_MAX ? UINT32_MAX : (uint32_t)kb;
    return PosFileOk;
}

/* ---- loader ---- */

static void close_fd(int fd) { (void)close(fd); }
static void close_dir(void* d) { (void)closedir((DIR*)d); }

void pos_api_files_close_all(void) {
    if (s_files == NULL) return;
    const int n = pos_file_table_close_all(&s_files->table, close_fd, close_dir);
    if (n > 0) ESP_LOGI(TAG, "app files: closed %d left open", n);
}
