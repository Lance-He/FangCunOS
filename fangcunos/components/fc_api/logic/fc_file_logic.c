#include "fc_file_logic.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>

#define SEG_MAX 63
#define FC_MAX_2GB 0x7FFFFFFFll

static const char k_prefix_app[] = "app:";
static const char k_prefix_shared[] = "shared:";

static bool bad_char(unsigned char c) {
    return c < 0x20 || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
           c == '|';
}

int fc_file_path_parse(const char* path, bool allow_empty, FcFileRoot* root, const char** rel) {
    if (path == NULL) return FcFileErrArg;
    if (strlen(path) > FC_FILE_PATH_MAX) return FcFileErrPath;
    FcFileRoot r = FcFileRootData;
    const char* p = path;
    if (strncmp(p, k_prefix_app, sizeof(k_prefix_app) - 1) == 0) {
        r = FcFileRootApp;
        p += sizeof(k_prefix_app) - 1;
    } else if (strncmp(p, k_prefix_shared, sizeof(k_prefix_shared) - 1) == 0) {
        r = FcFileRootShared;
        p += sizeof(k_prefix_shared) - 1;
    }
    if (*p == '\0') {
        if (!allow_empty) return FcFileErrPath;
    } else {
        // Segments of 1..63 bytes; no empty, "." or ".." segment (this also rules out a
        // leading or trailing '/'), no forbidden character.
        const char* seg = p;
        for (const char* q = p;; q++) {
            if (*q == '/' || *q == '\0') {
                const size_t n = (size_t)(q - seg);
                if (n == 0 || n > SEG_MAX) return FcFileErrPath;
                if ((n == 1 && seg[0] == '.') || (n == 2 && seg[0] == '.' && seg[1] == '.')) return FcFileErrPath;
                if (*q == '\0') break;
                seg = q + 1;
            } else if (bad_char((unsigned char)*q)) {
                return FcFileErrPath;
            }
        }
    }
    if (root != NULL) *root = r;
    if (rel != NULL) *rel = p;
    return FcFileOk;
}

/* An app id / dir becomes one path segment: it must be a harmless one. */
static bool name_ok(const char* s) {
    if (s == NULL || s[0] == '\0' || s[0] == '.' || strlen(s) > SEG_MAX + 1) return false;
    for (const char* q = s; *q != '\0'; q++) {
        if (*q == '/' || bad_char((unsigned char)*q)) return false;
    }
    return true;
}

int fc_file_resolve(const FcFileEnv* env, const char* path, bool allow_empty, bool write, FcFileTarget* out) {
    if (env == NULL || out == NULL) return FcFileErrArg;
    FcFileRoot root;
    const char* rel = NULL;
    const int err = fc_file_path_parse(path, allow_empty, &root, &rel);
    if (err != FcFileOk) return err;
    memset(out, 0, sizeof(*out));
    out->root = root;
    out->is_root = rel[0] == '\0';
    int n = 0;
    switch (root) {
        case FcFileRootData:
            if (env->data_root == NULL || !name_ok(env->app_id)) return FcFileErrArg;
            n = snprintf(out->full, sizeof(out->full), "%s/%s", env->data_root, env->app_id);
            break;
        case FcFileRootApp:
            if (env->apps_root == NULL || !name_ok(env->app_dir)) return FcFileErrArg;
            if (write) return FcFileErrDenied;
            n = snprintf(out->full, sizeof(out->full), "%s/%s", env->apps_root, env->app_dir);
            break;
        case FcFileRootShared:
        default:
            if (env->shared_root == NULL) return FcFileErrArg;
            if ((env->perms & FC_FILE_PERM_SHARED) == 0) return FcFileErrDenied;
            n = snprintf(out->full, sizeof(out->full), "%s", env->shared_root);
            break;
    }
    if (n < 0 || (size_t)n >= sizeof(out->full)) return FcFileErrArg;
    out->base_len = (size_t)n;
    if (!out->is_root) {
        const int m = snprintf(out->full + n, sizeof(out->full) - (size_t)n, "/%s", rel);
        if (m < 0 || (size_t)(n + m) >= sizeof(out->full)) return FcFileErrPath;
    }
    return FcFileOk;
}

#define FLAGS_ALL (FC_FILE_READ | FC_FILE_WRITE | FC_FILE_CREATE | FC_FILE_TRUNC | FC_FILE_APPEND)

int fc_file_open_flags(uint32_t flags, int* oflags, bool* need_exist) {
    if (oflags == NULL || need_exist == NULL) return FcFileErrArg;
    if ((flags & ~FLAGS_ALL) != 0) return FcFileErrArg;
    const bool rd = (flags & FC_FILE_READ) != 0;
    const bool wr = (flags & FC_FILE_WRITE) != 0;
    if (!rd && !wr) return FcFileErrArg;
    if (!wr && (flags & (FC_FILE_CREATE | FC_FILE_TRUNC | FC_FILE_APPEND)) != 0) return FcFileErrArg;
    int o = rd && wr ? O_RDWR : (wr ? O_WRONLY : O_RDONLY);
    // FatFs (vfs_fat) opens O_TRUNC without O_CREAT as "open existing" and creates the
    // file for O_APPEND: so TRUNC always goes with O_CREAT after an existence check,
    // and APPEND is done by seeking to the end before each write.
    if (flags & FC_FILE_CREATE) o |= O_CREAT;
    if (flags & FC_FILE_TRUNC) o |= O_CREAT | O_TRUNC;
#ifdef O_BINARY
    o |= O_BINARY;
#endif
    *oflags = o;
    *need_exist = wr && (flags & FC_FILE_CREATE) == 0;
    return FcFileOk;
}

bool fc_file_can_read(uint32_t flags) { return (flags & FC_FILE_READ) != 0; }
bool fc_file_can_write(uint32_t flags) { return (flags & FC_FILE_WRITE) != 0; }

int fc_file_err_from_errno(int err) {
    switch (err) {
        case ENOENT:
        case ENOTDIR: return FcFileErrNotFound;
        case EEXIST:
#ifdef ENOTEMPTY
        case ENOTEMPTY:
#endif
            return FcFileErrExists;
        case ENOSPC: return FcFileErrNoSpace;
        case ENAMETOOLONG: return FcFileErrPath;
        case EBADF: return FcFileErrArg;
        case EMFILE:
        case ENFILE: return FcFileErrTooMany;
        default: return FcFileErrIo;
    }
}

int fc_file_io_check(const void* buf, uint32_t size) {
    if (size > FC_FILE_IO_MAX) return FcFileErrArg;
    if (size > 0 && buf == NULL) return FcFileErrArg;
    return FcFileOk;
}

bool fc_file_write_fits(int64_t pos, uint32_t size) { return pos >= 0 && pos + (int64_t)size <= FC_MAX_2GB; }

int64_t fc_file_seek_target(int64_t cur, int64_t end, int32_t offset, int whence) {
    int64_t base;
    switch (whence) {
        case FC_SEEK_SET: base = 0; break;
        case FC_SEEK_CUR: base = cur; break;
        case FC_SEEK_END: base = end; break;
        default: return -1;
    }
    const int64_t t = base + offset;
    return (t < 0 || t > FC_MAX_2GB) ? -1 : t;
}

bool fc_file_entry_listed(const char* name) {
    if (name == NULL) return false;
    const size_t n = strlen(name);
    if (n == 0 || n > SEG_MAX) return false;
    return strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}

/* ---- handle table ---- */

#define DIR_SLOT FC_FILE_FILES_MAX
#define GEN_MAX 0x0FFFFFFFu

static uint32_t next_gen(FcFileTable* t) {
    if (++t->next_gen > GEN_MAX || t->next_gen == 0) t->next_gen = 1;
    return t->next_gen;
}

static int make_handle(uint32_t gen, int slot) { return (int)((gen << 3) | (uint32_t)slot); }

void fc_file_table_init(FcFileTable* t) {
    memset(t, 0, sizeof(*t));
    for (int i = 0; i < FC_FILE_FILES_MAX; i++) t->file[i].fd = -1;
}

int fc_file_table_add(FcFileTable* t, int fd, uint32_t flags) {
    for (int i = 0; i < FC_FILE_FILES_MAX; i++) {
        FcFileSlot* s = &t->file[i];
        if (s->used) continue;
        s->used = true;
        s->fd = fd;
        s->flags = flags;
        s->gen = next_gen(t);
        return make_handle(s->gen, i);
    }
    return FcFileErrTooMany;
}

FcFileSlot* fc_file_table_get(FcFileTable* t, int handle) {
    if (t == NULL || handle < 0) return NULL;
    const int slot = handle & 7;
    const uint32_t gen = (uint32_t)handle >> 3;
    if (slot >= FC_FILE_FILES_MAX) return NULL;
    FcFileSlot* s = &t->file[slot];
    return (s->used && s->gen == gen) ? s : NULL;
}

int fc_file_table_remove(FcFileTable* t, int handle) {
    FcFileSlot* s = fc_file_table_get(t, handle);
    if (s == NULL) return -1;
    const int fd = s->fd;
    s->used = false;
    s->fd = -1;
    s->flags = 0;
    return fd;
}

bool fc_file_table_dir_free(const FcFileTable* t) { return !t->dir_used; }

int fc_file_table_add_dir(FcFileTable* t, void* dir) {
    if (t->dir_used) return FcFileErrTooMany;
    t->dir_used = true;
    t->dir = dir;
    t->dir_gen = next_gen(t);
    return make_handle(t->dir_gen, DIR_SLOT);
}

void* fc_file_table_get_dir(FcFileTable* t, int handle) {
    if (t == NULL || handle < 0 || (handle & 7) != DIR_SLOT) return NULL;
    if (!t->dir_used || t->dir_gen != ((uint32_t)handle >> 3)) return NULL;
    return t->dir;
}

void* fc_file_table_remove_dir(FcFileTable* t, int handle) {
    void* d = fc_file_table_get_dir(t, handle);
    if (d == NULL) return NULL;
    t->dir_used = false;
    t->dir = NULL;
    return d;
}

int fc_file_table_close_all(FcFileTable* t, void (*close_fd)(int fd), void (*close_dir)(void* dir)) {
    int n = 0;
    for (int i = 0; i < FC_FILE_FILES_MAX; i++) {
        FcFileSlot* s = &t->file[i];
        if (!s->used) continue;
        if (close_fd != NULL) close_fd(s->fd);
        s->used = false;
        s->fd = -1;
        s->flags = 0;
        n++;
    }
    if (t->dir_used) {
        if (close_dir != NULL) close_dir(t->dir);
        t->dir_used = false;
        t->dir = NULL;
        n++;
    }
    return n;
}
