/*
 * Host tests for logic/pos_file_logic.c: the app file API rules (M5 spec §3).
 */
#include <errno.h>
#include <fcntl.h>
#include <string.h>

#include "pos_file_logic.h"
#include "pos_test.h"

static int parse(const char* p) { return pos_file_path_parse(p, false, NULL, NULL); }
static int parse_empty_ok(const char* p) { return pos_file_path_parse(p, true, NULL, NULL); }

POS_TEST(path_prefixes_and_roots) {
    PosFileRoot r;
    const char* rel;
    POS_EXPECT_EQ_INT(pos_file_path_parse("name.txt", false, &r, &rel), PosFileOk);
    POS_EXPECT_EQ_INT(r, PosFileRootData);
    POS_EXPECT(strcmp(rel, "name.txt") == 0);
    POS_EXPECT_EQ_INT(pos_file_path_parse("sub/name.txt", false, &r, &rel), PosFileOk);
    POS_EXPECT_EQ_INT(r, PosFileRootData);
    POS_EXPECT_EQ_INT(pos_file_path_parse("app:name.png", false, &r, &rel), PosFileOk);
    POS_EXPECT_EQ_INT(r, PosFileRootApp);
    POS_EXPECT(strcmp(rel, "name.png") == 0);
    POS_EXPECT_EQ_INT(pos_file_path_parse("shared:book.txt", false, &r, &rel), PosFileOk);
    POS_EXPECT_EQ_INT(r, PosFileRootShared);
    POS_EXPECT(strcmp(rel, "book.txt") == 0);
    // Any other prefix is a ':' in a name.
    POS_EXPECT_EQ_INT(parse("sd:x"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("APP:x"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("app:app:x"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("shared:sub:x"), PosFileErrPath);
    POS_EXPECT_EQ_INT(pos_file_path_parse(NULL, true, &r, &rel), PosFileErrArg);
}

POS_TEST(path_empty_only_where_allowed) {
    PosFileRoot r;
    const char* rel;
    POS_EXPECT_EQ_INT(parse(""), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("app:"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("shared:"), PosFileErrPath);
    POS_EXPECT_EQ_INT(pos_file_path_parse("", true, &r, &rel), PosFileOk);
    POS_EXPECT_EQ_INT(r, PosFileRootData);
    POS_EXPECT(rel[0] == '\0');
    POS_EXPECT_EQ_INT(pos_file_path_parse("app:", true, &r, &rel), PosFileOk);
    POS_EXPECT_EQ_INT(r, PosFileRootApp);
    POS_EXPECT_EQ_INT(pos_file_path_parse("shared:", true, &r, &rel), PosFileOk);
    POS_EXPECT_EQ_INT(r, PosFileRootShared);
}

POS_TEST(path_total_length) {
    char p[200];
    // 127 bytes: two segments of 63 joined by '/'
    memset(p, 'a', 127);
    p[63] = '/';
    p[127] = '\0';
    POS_EXPECT_EQ_INT(parse(p), PosFileOk);
    p[127] = 'a';
    p[128] = '\0';
    POS_EXPECT_EQ_INT(parse(p), PosFileErrPath);  // 128
    // The prefix counts too.
    memcpy(p, "shared:", 7);
    memset(p + 7, 'b', 120);
    p[7 + 60] = '/';
    p[127] = '\0';
    POS_EXPECT_EQ_INT(parse(p), PosFileOk);
    p[127] = 'b';
    p[128] = '\0';
    POS_EXPECT_EQ_INT(parse(p), PosFileErrPath);
}

POS_TEST(path_segments) {
    char seg[70];
    memset(seg, 'x', 63);
    seg[63] = '\0';
    POS_EXPECT_EQ_INT(parse(seg), PosFileOk);
    seg[63] = 'x';
    seg[64] = '\0';
    POS_EXPECT_EQ_INT(parse(seg), PosFileErrPath);  // 64-byte segment
    POS_EXPECT_EQ_INT(parse("a/b/c/d/e/f"), PosFileOk);
    POS_EXPECT_EQ_INT(parse("/a"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("a/"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("a//b"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("/"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse(".."), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("a/../b"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("."), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("./a"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("a/."), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("app:../x"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("shared:/x"), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse_empty_ok("app:/"), PosFileErrPath);
    // Dots inside a name are fine.
    POS_EXPECT_EQ_INT(parse(".hidden"), PosFileOk);
    POS_EXPECT_EQ_INT(parse("..."), PosFileOk);
    POS_EXPECT_EQ_INT(parse("a..b"), PosFileOk);
    POS_EXPECT_EQ_INT(parse("save.v2.json"), PosFileOk);
}

POS_TEST(path_characters) {
    static const char* const bad[] = { "a\\b", "a:b", "a*b", "a?b", "a\"b", "a<b", "a>b", "a|b", "a\tb", "a\nb",
                                       "a\x01" "b", "a\x1f" "b", "app:x:y", "shared:\\x" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) POS_EXPECT_EQ_INT(parse(bad[i]), PosFileErrPath);
    POS_EXPECT_EQ_INT(parse("a b"), PosFileOk);
    POS_EXPECT_EQ_INT(parse("a-b_c+d=e(1)[2]{3}~!@#$%^&,;'"), PosFileOk);
    POS_EXPECT_EQ_INT(parse("\xE7\x94\xBB\xE6\x9D\xBF.txt"), PosFileOk);  // UTF-8 names
    POS_EXPECT_EQ_INT(parse("a\x7f" "b"), PosFileOk);  // only < 0x20 counts as control here
}

static PosFileEnv env(uint32_t perms) {
    PosFileEnv e = { "/sdcard/PicoOS/data", "/sdcard/PicoOS/apps", "/sdcard/PicoOS/shared",
                     "com.picoos.sketch", "com.picoos.sketch", perms };
    return e;
}

POS_TEST(resolve_three_roots) {
    PosFileEnv e = env(POS_FILE_PERM_SHARED);
    PosFileTarget t;
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "sub/name.txt", false, true, &t), PosFileOk);
    POS_EXPECT(strcmp(t.full, "/sdcard/PicoOS/data/com.picoos.sketch/sub/name.txt") == 0);
    POS_EXPECT_EQ_INT(t.base_len, strlen("/sdcard/PicoOS/data/com.picoos.sketch"));
    POS_EXPECT(!t.is_root);
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "app:icon.g4", false, false, &t), PosFileOk);
    POS_EXPECT(strcmp(t.full, "/sdcard/PicoOS/apps/com.picoos.sketch/icon.g4") == 0);
    POS_EXPECT_EQ_INT(t.root, PosFileRootApp);
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "shared:books/a.txt", false, true, &t), PosFileOk);
    POS_EXPECT(strcmp(t.full, "/sdcard/PicoOS/shared/books/a.txt") == 0);
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "", true, false, &t), PosFileOk);
    POS_EXPECT(strcmp(t.full, "/sdcard/PicoOS/data/com.picoos.sketch") == 0);
    POS_EXPECT(t.is_root);
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "shared:", true, false, &t), PosFileOk);
    POS_EXPECT(strcmp(t.full, "/sdcard/PicoOS/shared") == 0);
    // Data uses the id, app: the install directory.
    e.app_id = "com.x.id";
    e.app_dir = "com.x.dir";
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "a", false, false, &t), PosFileOk);
    POS_EXPECT(strcmp(t.full, "/sdcard/PicoOS/data/com.x.id/a") == 0);
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "app:a", false, false, &t), PosFileOk);
    POS_EXPECT(strcmp(t.full, "/sdcard/PicoOS/apps/com.x.dir/a") == 0);
}

POS_TEST(resolve_permissions) {
    PosFileEnv e = env(0);
    PosFileTarget t;
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "app:x", false, true, &t), PosFileErrDenied);   // app: is read only
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "app:x", false, false, &t), PosFileOk);
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "shared:x", false, false, &t), PosFileErrDenied);  // no files.shared
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "shared:x", false, true, &t), PosFileErrDenied);
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "shared:", true, false, &t), PosFileErrDenied);
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "x", false, true, &t), PosFileOk);  // own data: always
    e.perms = POS_FILE_PERM_SHARED;
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "shared:x", false, true, &t), PosFileOk);
    // Path errors win over permissions.
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "app:../x", false, true, &t), PosFileErrPath);
}

POS_TEST(resolve_needs_a_sane_app) {
    PosFileEnv e = env(POS_FILE_PERM_SHARED);
    PosFileTarget t;
    e.app_id = "";
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "x", false, false, &t), PosFileErrArg);
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "shared:x", false, false, &t), PosFileOk);  // not tied to the app
    e.app_id = "../evil";
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "x", false, false, &t), PosFileErrArg);
    e.app_id = "a/b";
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "x", false, false, &t), PosFileErrArg);
    e.app_id = NULL;
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "x", false, false, &t), PosFileErrArg);
    e = env(0);
    e.app_dir = ".staging";
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "app:x", false, false, &t), PosFileErrArg);
    POS_EXPECT_EQ_INT(pos_file_resolve(NULL, "x", false, false, &t), PosFileErrArg);
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, "x", false, false, NULL), PosFileErrArg);
    // The longest legal path under the longest id still fits.
    char id[65], p[128];
    memset(id, 'i', 64);
    id[64] = '\0';
    memset(p, 'p', 127);
    p[63] = '/';
    p[127] = '\0';
    e = env(0);
    e.app_id = id;
    POS_EXPECT_EQ_INT(pos_file_resolve(&e, p, false, true, &t), PosFileOk);
    POS_EXPECT_EQ_INT(strlen(t.full), strlen("/sdcard/PicoOS/data/") + 64 + 1 + 127);
}

POS_TEST(open_flags) {
    int o;
    bool ex;
    POS_EXPECT_EQ_INT(pos_file_open_flags(POS_FILE_READ, &o, &ex), PosFileOk);
    POS_EXPECT_EQ_INT(o & O_ACCMODE, O_RDONLY);
    POS_EXPECT(!ex);
    POS_EXPECT_EQ_INT(pos_file_open_flags(POS_FILE_WRITE, &o, &ex), PosFileOk);
    POS_EXPECT_EQ_INT(o & O_ACCMODE, O_WRONLY);
    POS_EXPECT((o & O_CREAT) == 0);
    POS_EXPECT(ex);  // WRITE without CREATE: the file must exist
    POS_EXPECT_EQ_INT(pos_file_open_flags(POS_FILE_READ | POS_FILE_WRITE | POS_FILE_CREATE, &o, &ex), PosFileOk);
    POS_EXPECT_EQ_INT(o & O_ACCMODE, O_RDWR);
    POS_EXPECT(o & O_CREAT);
    POS_EXPECT(!ex);
    POS_EXPECT_EQ_INT(pos_file_open_flags(POS_FILE_WRITE | POS_FILE_TRUNC, &o, &ex), PosFileOk);
    POS_EXPECT((o & O_TRUNC) && (o & O_CREAT));  // FatFs needs O_CREAT to truncate
    POS_EXPECT(ex);
    POS_EXPECT_EQ_INT(pos_file_open_flags(POS_FILE_WRITE | POS_FILE_APPEND | POS_FILE_CREATE, &o, &ex), PosFileOk);
    POS_EXPECT((o & O_APPEND) == 0);  // done by seeking before each write
    POS_EXPECT_EQ_INT(pos_file_open_flags(0, &o, &ex), PosFileErrArg);
    POS_EXPECT_EQ_INT(pos_file_open_flags(POS_FILE_READ | POS_FILE_CREATE, &o, &ex), PosFileErrArg);
    POS_EXPECT_EQ_INT(pos_file_open_flags(POS_FILE_READ | POS_FILE_TRUNC, &o, &ex), PosFileErrArg);
    POS_EXPECT_EQ_INT(pos_file_open_flags(POS_FILE_READ | POS_FILE_APPEND, &o, &ex), PosFileErrArg);
    POS_EXPECT_EQ_INT(pos_file_open_flags(POS_FILE_READ | 0x20u, &o, &ex), PosFileErrArg);
    POS_EXPECT_EQ_INT(pos_file_open_flags(POS_FILE_READ, NULL, &ex), PosFileErrArg);
    POS_EXPECT(pos_file_can_read(POS_FILE_READ | POS_FILE_WRITE));
    POS_EXPECT(!pos_file_can_read(POS_FILE_WRITE));
    POS_EXPECT(pos_file_can_write(POS_FILE_WRITE));
    POS_EXPECT(!pos_file_can_write(POS_FILE_READ));
}

POS_TEST(errno_mapping) {
    POS_EXPECT_EQ_INT(pos_file_err_from_errno(ENOENT), PosFileErrNotFound);
    POS_EXPECT_EQ_INT(pos_file_err_from_errno(ENOTDIR), PosFileErrNotFound);
    POS_EXPECT_EQ_INT(pos_file_err_from_errno(EEXIST), PosFileErrExists);
    POS_EXPECT_EQ_INT(pos_file_err_from_errno(ENOTEMPTY), PosFileErrExists);
    POS_EXPECT_EQ_INT(pos_file_err_from_errno(ENOSPC), PosFileErrNoSpace);
    POS_EXPECT_EQ_INT(pos_file_err_from_errno(EIO), PosFileErrIo);
    POS_EXPECT_EQ_INT(pos_file_err_from_errno(EACCES), PosFileErrIo);
    POS_EXPECT_EQ_INT(pos_file_err_from_errno(EBADF), PosFileErrArg);
    POS_EXPECT_EQ_INT(pos_file_err_from_errno(0), PosFileErrIo);
}

POS_TEST(io_limits) {
    char b[4] = { 0 };
    POS_EXPECT_EQ_INT(pos_file_io_check(b, 0), PosFileOk);
    POS_EXPECT_EQ_INT(pos_file_io_check(NULL, 0), PosFileOk);
    POS_EXPECT_EQ_INT(pos_file_io_check(b, POS_FILE_IO_MAX), PosFileOk);
    POS_EXPECT_EQ_INT(pos_file_io_check(b, POS_FILE_IO_MAX + 1), PosFileErrArg);
    POS_EXPECT_EQ_INT(pos_file_io_check(NULL, 1), PosFileErrArg);
    POS_EXPECT(pos_file_write_fits(0, POS_FILE_IO_MAX));
    POS_EXPECT(pos_file_write_fits(0x7FFFFFFFll - 10, 10));
    POS_EXPECT(!pos_file_write_fits(0x7FFFFFFFll - 10, 11));
    POS_EXPECT(!pos_file_write_fits(-1, 1));
    POS_EXPECT_EQ_INT(pos_file_seek_target(10, 100, 5, POS_SEEK_SET), 5);
    POS_EXPECT_EQ_INT(pos_file_seek_target(10, 100, 5, POS_SEEK_CUR), 15);
    POS_EXPECT_EQ_INT(pos_file_seek_target(10, 100, -5, POS_SEEK_END), 95);
    POS_EXPECT_EQ_INT(pos_file_seek_target(10, 100, 50, POS_SEEK_END), 150);  // past the end is fine
    POS_EXPECT_EQ_INT(pos_file_seek_target(10, 100, -11, POS_SEEK_CUR), -1);
    POS_EXPECT_EQ_INT(pos_file_seek_target(10, 100, -1, POS_SEEK_SET), -1);
    POS_EXPECT_EQ_INT(pos_file_seek_target(0x7FFFFFF0ll, 0, 0x10, POS_SEEK_CUR), -1);
    POS_EXPECT_EQ_INT(pos_file_seek_target(0, 0, 0, 3), -1);
}

POS_TEST(directory_entries) {
    POS_EXPECT(pos_file_entry_listed("a.txt"));
    POS_EXPECT(pos_file_entry_listed(".hidden"));
    POS_EXPECT(!pos_file_entry_listed("."));
    POS_EXPECT(!pos_file_entry_listed(".."));
    POS_EXPECT(!pos_file_entry_listed(""));
    POS_EXPECT(!pos_file_entry_listed(NULL));
    char n[70];
    memset(n, 'n', 63);
    n[63] = '\0';
    POS_EXPECT(pos_file_entry_listed(n));
    n[63] = 'n';
    n[64] = '\0';
    POS_EXPECT(!pos_file_entry_listed(n));  // skipped: does not fit PosDirEntry.name
}

static int s_closed_fds[8];
static int s_closed_fd_count;
static int s_closed_dirs;
static void close_fd(int fd) { s_closed_fds[s_closed_fd_count++] = fd; }
static void close_dir(void* d) {
    (void)d;
    s_closed_dirs++;
}

POS_TEST(table_four_files_one_dir) {
    PosFileTable t;
    pos_file_table_init(&t);
    int h[5];
    for (int i = 0; i < 4; i++) {
        h[i] = pos_file_table_add(&t, 100 + i, POS_FILE_READ);
        POS_EXPECT(h[i] >= 0);
        for (int j = 0; j < i; j++) POS_EXPECT(h[i] != h[j]);
    }
    POS_EXPECT_EQ_INT(pos_file_table_add(&t, 200, POS_FILE_READ), PosFileErrTooMany);
    int dummy;
    POS_EXPECT(pos_file_table_dir_free(&t));
    const int d = pos_file_table_add_dir(&t, &dummy);
    POS_EXPECT(d >= 0);
    POS_EXPECT(!pos_file_table_dir_free(&t));
    POS_EXPECT_EQ_INT(pos_file_table_add_dir(&t, &dummy), PosFileErrTooMany);
    POS_EXPECT(pos_file_table_get_dir(&t, d) == &dummy);
    POS_EXPECT(pos_file_table_get(&t, d) == NULL);           // a dir handle is not a file handle
    POS_EXPECT(pos_file_table_get_dir(&t, h[0]) == NULL);    // and the other way round
    POS_EXPECT_EQ_INT(pos_file_table_get(&t, h[2])->fd, 102);
    // Close one, open again: the old handle is dead even though the slot is reused.
    POS_EXPECT_EQ_INT(pos_file_table_remove(&t, h[1]), 101);
    POS_EXPECT_EQ_INT(pos_file_table_remove(&t, h[1]), -1);
    h[4] = pos_file_table_add(&t, 300, POS_FILE_WRITE);
    POS_EXPECT(h[4] >= 0 && h[4] != h[1]);
    POS_EXPECT(pos_file_table_get(&t, h[1]) == NULL);
    POS_EXPECT_EQ_INT(pos_file_table_get(&t, h[4])->flags, POS_FILE_WRITE);
    POS_EXPECT(pos_file_table_remove_dir(&t, d) == &dummy);
    POS_EXPECT(pos_file_table_remove_dir(&t, d) == NULL);
    POS_EXPECT(pos_file_table_get(&t, -1) == NULL);
    POS_EXPECT(pos_file_table_get(&t, 12345) == NULL);
    POS_EXPECT(pos_file_table_get_dir(&t, -4) == NULL);
}

POS_TEST(table_close_all) {
    PosFileTable t;
    pos_file_table_init(&t);
    s_closed_fd_count = 0;
    s_closed_dirs = 0;
    POS_EXPECT_EQ_INT(pos_file_table_close_all(&t, close_fd, close_dir), 0);  // nothing open: fine
    const int a = pos_file_table_add(&t, 7, POS_FILE_READ);
    const int b = pos_file_table_add(&t, 8, POS_FILE_WRITE);
    int dummy;
    const int d = pos_file_table_add_dir(&t, &dummy);
    POS_EXPECT_EQ_INT(pos_file_table_remove(&t, a), 7);
    POS_EXPECT_EQ_INT(pos_file_table_close_all(&t, close_fd, close_dir), 2);
    POS_EXPECT_EQ_INT(s_closed_fd_count, 1);
    POS_EXPECT_EQ_INT(s_closed_fds[0], 8);
    POS_EXPECT_EQ_INT(s_closed_dirs, 1);
    POS_EXPECT(pos_file_table_get(&t, b) == NULL);
    POS_EXPECT(pos_file_table_get_dir(&t, d) == NULL);
    // Everything is free again.
    for (int i = 0; i < 4; i++) POS_EXPECT(pos_file_table_add(&t, i, POS_FILE_READ) >= 0);
    POS_EXPECT(pos_file_table_add_dir(&t, &dummy) >= 0);
    POS_EXPECT_EQ_INT(pos_file_table_close_all(&t, close_fd, close_dir), 5);
    POS_EXPECT_EQ_INT(pos_file_table_close_all(&t, NULL, NULL), 0);
}

POS_TEST(table_generations_wrap) {
    PosFileTable t;
    pos_file_table_init(&t);
    t.next_gen = 0x0FFFFFFEu;
    const int a = pos_file_table_add(&t, 1, POS_FILE_READ);
    pos_file_table_remove(&t, a);
    const int b = pos_file_table_add(&t, 2, POS_FILE_READ);  // generation wraps to 1
    POS_EXPECT(a >= 0 && b >= 0);
    POS_EXPECT(pos_file_table_get(&t, b) != NULL);
    POS_EXPECT(pos_file_table_get(&t, a) == NULL);
}

static const PosTestCase k_cases[] = {
    POS_CASE(path_prefixes_and_roots), POS_CASE(path_empty_only_where_allowed), POS_CASE(path_total_length),
    POS_CASE(path_segments),           POS_CASE(path_characters),               POS_CASE(resolve_three_roots),
    POS_CASE(resolve_permissions),     POS_CASE(resolve_needs_a_sane_app),      POS_CASE(open_flags),
    POS_CASE(errno_mapping),           POS_CASE(io_limits),                     POS_CASE(directory_entries),
    POS_CASE(table_four_files_one_dir), POS_CASE(table_close_all),              POS_CASE(table_generations_wrap),
};
const PosTestSuite pos_api_suite_files = POS_SUITE("files", k_cases);
