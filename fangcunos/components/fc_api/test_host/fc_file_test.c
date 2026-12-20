/*
 * Host tests for logic/fc_file_logic.c: the app file API rules (M5 spec §3).
 */
#include <errno.h>
#include <fcntl.h>
#include <string.h>

#include "fc_file_logic.h"
#include "fc_test.h"

static int parse(const char* p) { return fc_file_path_parse(p, false, NULL, NULL); }
static int parse_empty_ok(const char* p) { return fc_file_path_parse(p, true, NULL, NULL); }

FC_TEST(path_prefixes_and_roots) {
    FcFileRoot r;
    const char* rel;
    FC_EXPECT_EQ_INT(fc_file_path_parse("name.txt", false, &r, &rel), FcFileOk);
    FC_EXPECT_EQ_INT(r, FcFileRootData);
    FC_EXPECT(strcmp(rel, "name.txt") == 0);
    FC_EXPECT_EQ_INT(fc_file_path_parse("sub/name.txt", false, &r, &rel), FcFileOk);
    FC_EXPECT_EQ_INT(r, FcFileRootData);
    FC_EXPECT_EQ_INT(fc_file_path_parse("app:name.png", false, &r, &rel), FcFileOk);
    FC_EXPECT_EQ_INT(r, FcFileRootApp);
    FC_EXPECT(strcmp(rel, "name.png") == 0);
    FC_EXPECT_EQ_INT(fc_file_path_parse("shared:book.txt", false, &r, &rel), FcFileOk);
    FC_EXPECT_EQ_INT(r, FcFileRootShared);
    FC_EXPECT(strcmp(rel, "book.txt") == 0);
    // Any other prefix is a ':' in a name.
    FC_EXPECT_EQ_INT(parse("sd:x"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("APP:x"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("app:app:x"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("shared:sub:x"), FcFileErrPath);
    FC_EXPECT_EQ_INT(fc_file_path_parse(NULL, true, &r, &rel), FcFileErrArg);
}

FC_TEST(path_empty_only_where_allowed) {
    FcFileRoot r;
    const char* rel;
    FC_EXPECT_EQ_INT(parse(""), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("app:"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("shared:"), FcFileErrPath);
    FC_EXPECT_EQ_INT(fc_file_path_parse("", true, &r, &rel), FcFileOk);
    FC_EXPECT_EQ_INT(r, FcFileRootData);
    FC_EXPECT(rel[0] == '\0');
    FC_EXPECT_EQ_INT(fc_file_path_parse("app:", true, &r, &rel), FcFileOk);
    FC_EXPECT_EQ_INT(r, FcFileRootApp);
    FC_EXPECT_EQ_INT(fc_file_path_parse("shared:", true, &r, &rel), FcFileOk);
    FC_EXPECT_EQ_INT(r, FcFileRootShared);
}

FC_TEST(path_total_length) {
    char p[200];
    // 127 bytes: two segments of 63 joined by '/'
    memset(p, 'a', 127);
    p[63] = '/';
    p[127] = '\0';
    FC_EXPECT_EQ_INT(parse(p), FcFileOk);
    p[127] = 'a';
    p[128] = '\0';
    FC_EXPECT_EQ_INT(parse(p), FcFileErrPath);  // 128
    // The prefix counts too.
    memcpy(p, "shared:", 7);
    memset(p + 7, 'b', 120);
    p[7 + 60] = '/';
    p[127] = '\0';
    FC_EXPECT_EQ_INT(parse(p), FcFileOk);
    p[127] = 'b';
    p[128] = '\0';
    FC_EXPECT_EQ_INT(parse(p), FcFileErrPath);
}

FC_TEST(path_segments) {
    char seg[70];
    memset(seg, 'x', 63);
    seg[63] = '\0';
    FC_EXPECT_EQ_INT(parse(seg), FcFileOk);
    seg[63] = 'x';
    seg[64] = '\0';
    FC_EXPECT_EQ_INT(parse(seg), FcFileErrPath);  // 64-byte segment
    FC_EXPECT_EQ_INT(parse("a/b/c/d/e/f"), FcFileOk);
    FC_EXPECT_EQ_INT(parse("/a"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("a/"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("a//b"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("/"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse(".."), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("a/../b"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("."), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("./a"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("a/."), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("app:../x"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("shared:/x"), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse_empty_ok("app:/"), FcFileErrPath);
    // Dots inside a name are fine.
    FC_EXPECT_EQ_INT(parse(".hidden"), FcFileOk);
    FC_EXPECT_EQ_INT(parse("..."), FcFileOk);
    FC_EXPECT_EQ_INT(parse("a..b"), FcFileOk);
    FC_EXPECT_EQ_INT(parse("save.v2.json"), FcFileOk);
}

FC_TEST(path_characters) {
    static const char* const bad[] = { "a\\b", "a:b", "a*b", "a?b", "a\"b", "a<b", "a>b", "a|b", "a\tb", "a\nb",
                                       "a\x01" "b", "a\x1f" "b", "app:x:y", "shared:\\x" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) FC_EXPECT_EQ_INT(parse(bad[i]), FcFileErrPath);
    FC_EXPECT_EQ_INT(parse("a b"), FcFileOk);
    FC_EXPECT_EQ_INT(parse("a-b_c+d=e(1)[2]{3}~!@#$%^&,;'"), FcFileOk);
    FC_EXPECT_EQ_INT(parse("\xE7\x94\xBB\xE6\x9D\xBF.txt"), FcFileOk);  // UTF-8 names
    FC_EXPECT_EQ_INT(parse("a\x7f" "b"), FcFileOk);  // only < 0x20 counts as control here
}

static FcFileEnv env(uint32_t perms) {
    FcFileEnv e = { "/sdcard/FangCun/data", "/sdcard/FangCun/apps", "/sdcard/FangCun/shared",
                     "com.fangcun.sketch", "com.fangcun.sketch", perms };
    return e;
}

FC_TEST(resolve_three_roots) {
    FcFileEnv e = env(FC_FILE_PERM_SHARED);
    FcFileTarget t;
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "sub/name.txt", false, true, &t), FcFileOk);
    FC_EXPECT(strcmp(t.full, "/sdcard/FangCun/data/com.fangcun.sketch/sub/name.txt") == 0);
    FC_EXPECT_EQ_INT(t.base_len, strlen("/sdcard/FangCun/data/com.fangcun.sketch"));
    FC_EXPECT(!t.is_root);
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "app:icon.g4", false, false, &t), FcFileOk);
    FC_EXPECT(strcmp(t.full, "/sdcard/FangCun/apps/com.fangcun.sketch/icon.g4") == 0);
    FC_EXPECT_EQ_INT(t.root, FcFileRootApp);
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "shared:books/a.txt", false, true, &t), FcFileOk);
    FC_EXPECT(strcmp(t.full, "/sdcard/FangCun/shared/books/a.txt") == 0);
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "", true, false, &t), FcFileOk);
    FC_EXPECT(strcmp(t.full, "/sdcard/FangCun/data/com.fangcun.sketch") == 0);
    FC_EXPECT(t.is_root);
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "shared:", true, false, &t), FcFileOk);
    FC_EXPECT(strcmp(t.full, "/sdcard/FangCun/shared") == 0);
    // Data uses the id, app: the install directory.
    e.app_id = "com.x.id";
    e.app_dir = "com.x.dir";
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "a", false, false, &t), FcFileOk);
    FC_EXPECT(strcmp(t.full, "/sdcard/FangCun/data/com.x.id/a") == 0);
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "app:a", false, false, &t), FcFileOk);
    FC_EXPECT(strcmp(t.full, "/sdcard/FangCun/apps/com.x.dir/a") == 0);
}

FC_TEST(resolve_permissions) {
    FcFileEnv e = env(0);
    FcFileTarget t;
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "app:x", false, true, &t), FcFileErrDenied);   // app: is read only
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "app:x", false, false, &t), FcFileOk);
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "shared:x", false, false, &t), FcFileErrDenied);  // no files.shared
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "shared:x", false, true, &t), FcFileErrDenied);
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "shared:", true, false, &t), FcFileErrDenied);
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "x", false, true, &t), FcFileOk);  // own data: always
    e.perms = FC_FILE_PERM_SHARED;
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "shared:x", false, true, &t), FcFileOk);
    // Path errors win over permissions.
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "app:../x", false, true, &t), FcFileErrPath);
}

FC_TEST(resolve_needs_a_sane_app) {
    FcFileEnv e = env(FC_FILE_PERM_SHARED);
    FcFileTarget t;
    e.app_id = "";
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "x", false, false, &t), FcFileErrArg);
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "shared:x", false, false, &t), FcFileOk);  // not tied to the app
    e.app_id = "../evil";
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "x", false, false, &t), FcFileErrArg);
    e.app_id = "a/b";
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "x", false, false, &t), FcFileErrArg);
    e.app_id = NULL;
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "x", false, false, &t), FcFileErrArg);
    e = env(0);
    e.app_dir = ".staging";
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "app:x", false, false, &t), FcFileErrArg);
    FC_EXPECT_EQ_INT(fc_file_resolve(NULL, "x", false, false, &t), FcFileErrArg);
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, "x", false, false, NULL), FcFileErrArg);
    // The longest legal path under the longest id still fits.
    char id[65], p[128];
    memset(id, 'i', 64);
    id[64] = '\0';
    memset(p, 'p', 127);
    p[63] = '/';
    p[127] = '\0';
    e = env(0);
    e.app_id = id;
    FC_EXPECT_EQ_INT(fc_file_resolve(&e, p, false, true, &t), FcFileOk);
    FC_EXPECT_EQ_INT(strlen(t.full), strlen("/sdcard/FangCun/data/") + 64 + 1 + 127);
}

FC_TEST(open_flags) {
    int o;
    bool ex;
    FC_EXPECT_EQ_INT(fc_file_open_flags(FC_FILE_READ, &o, &ex), FcFileOk);
    FC_EXPECT_EQ_INT(o & O_ACCMODE, O_RDONLY);
    FC_EXPECT(!ex);
    FC_EXPECT_EQ_INT(fc_file_open_flags(FC_FILE_WRITE, &o, &ex), FcFileOk);
    FC_EXPECT_EQ_INT(o & O_ACCMODE, O_WRONLY);
    FC_EXPECT((o & O_CREAT) == 0);
    FC_EXPECT(ex);  // WRITE without CREATE: the file must exist
    FC_EXPECT_EQ_INT(fc_file_open_flags(FC_FILE_READ | FC_FILE_WRITE | FC_FILE_CREATE, &o, &ex), FcFileOk);
    FC_EXPECT_EQ_INT(o & O_ACCMODE, O_RDWR);
    FC_EXPECT(o & O_CREAT);
    FC_EXPECT(!ex);
    FC_EXPECT_EQ_INT(fc_file_open_flags(FC_FILE_WRITE | FC_FILE_TRUNC, &o, &ex), FcFileOk);
    FC_EXPECT((o & O_TRUNC) && (o & O_CREAT));  // FatFs needs O_CREAT to truncate
    FC_EXPECT(ex);
    FC_EXPECT_EQ_INT(fc_file_open_flags(FC_FILE_WRITE | FC_FILE_APPEND | FC_FILE_CREATE, &o, &ex), FcFileOk);
    FC_EXPECT((o & O_APPEND) == 0);  // done by seeking before each write
    FC_EXPECT_EQ_INT(fc_file_open_flags(0, &o, &ex), FcFileErrArg);
    FC_EXPECT_EQ_INT(fc_file_open_flags(FC_FILE_READ | FC_FILE_CREATE, &o, &ex), FcFileErrArg);
    FC_EXPECT_EQ_INT(fc_file_open_flags(FC_FILE_READ | FC_FILE_TRUNC, &o, &ex), FcFileErrArg);
    FC_EXPECT_EQ_INT(fc_file_open_flags(FC_FILE_READ | FC_FILE_APPEND, &o, &ex), FcFileErrArg);
    FC_EXPECT_EQ_INT(fc_file_open_flags(FC_FILE_READ | 0x20u, &o, &ex), FcFileErrArg);
    FC_EXPECT_EQ_INT(fc_file_open_flags(FC_FILE_READ, NULL, &ex), FcFileErrArg);
    FC_EXPECT(fc_file_can_read(FC_FILE_READ | FC_FILE_WRITE));
    FC_EXPECT(!fc_file_can_read(FC_FILE_WRITE));
    FC_EXPECT(fc_file_can_write(FC_FILE_WRITE));
    FC_EXPECT(!fc_file_can_write(FC_FILE_READ));
}

FC_TEST(errno_mapping) {
    FC_EXPECT_EQ_INT(fc_file_err_from_errno(ENOENT), FcFileErrNotFound);
    FC_EXPECT_EQ_INT(fc_file_err_from_errno(ENOTDIR), FcFileErrNotFound);
    FC_EXPECT_EQ_INT(fc_file_err_from_errno(EEXIST), FcFileErrExists);
    FC_EXPECT_EQ_INT(fc_file_err_from_errno(ENOTEMPTY), FcFileErrExists);
    FC_EXPECT_EQ_INT(fc_file_err_from_errno(ENOSPC), FcFileErrNoSpace);
    FC_EXPECT_EQ_INT(fc_file_err_from_errno(EIO), FcFileErrIo);
    FC_EXPECT_EQ_INT(fc_file_err_from_errno(EACCES), FcFileErrIo);
    FC_EXPECT_EQ_INT(fc_file_err_from_errno(EBADF), FcFileErrArg);
    FC_EXPECT_EQ_INT(fc_file_err_from_errno(0), FcFileErrIo);
}

FC_TEST(io_limits) {
    char b[4] = { 0 };
    FC_EXPECT_EQ_INT(fc_file_io_check(b, 0), FcFileOk);
    FC_EXPECT_EQ_INT(fc_file_io_check(NULL, 0), FcFileOk);
    FC_EXPECT_EQ_INT(fc_file_io_check(b, FC_FILE_IO_MAX), FcFileOk);
    FC_EXPECT_EQ_INT(fc_file_io_check(b, FC_FILE_IO_MAX + 1), FcFileErrArg);
    FC_EXPECT_EQ_INT(fc_file_io_check(NULL, 1), FcFileErrArg);
    FC_EXPECT(fc_file_write_fits(0, FC_FILE_IO_MAX));
    FC_EXPECT(fc_file_write_fits(0x7FFFFFFFll - 10, 10));
    FC_EXPECT(!fc_file_write_fits(0x7FFFFFFFll - 10, 11));
    FC_EXPECT(!fc_file_write_fits(-1, 1));
    FC_EXPECT_EQ_INT(fc_file_seek_target(10, 100, 5, FC_SEEK_SET), 5);
    FC_EXPECT_EQ_INT(fc_file_seek_target(10, 100, 5, FC_SEEK_CUR), 15);
    FC_EXPECT_EQ_INT(fc_file_seek_target(10, 100, -5, FC_SEEK_END), 95);
    FC_EXPECT_EQ_INT(fc_file_seek_target(10, 100, 50, FC_SEEK_END), 150);  // past the end is fine
    FC_EXPECT_EQ_INT(fc_file_seek_target(10, 100, -11, FC_SEEK_CUR), -1);
    FC_EXPECT_EQ_INT(fc_file_seek_target(10, 100, -1, FC_SEEK_SET), -1);
    FC_EXPECT_EQ_INT(fc_file_seek_target(0x7FFFFFF0ll, 0, 0x10, FC_SEEK_CUR), -1);
    FC_EXPECT_EQ_INT(fc_file_seek_target(0, 0, 0, 3), -1);
}

FC_TEST(directory_entries) {
    FC_EXPECT(fc_file_entry_listed("a.txt"));
    FC_EXPECT(fc_file_entry_listed(".hidden"));
    FC_EXPECT(!fc_file_entry_listed("."));
    FC_EXPECT(!fc_file_entry_listed(".."));
    FC_EXPECT(!fc_file_entry_listed(""));
    FC_EXPECT(!fc_file_entry_listed(NULL));
    char n[70];
    memset(n, 'n', 63);
    n[63] = '\0';
    FC_EXPECT(fc_file_entry_listed(n));
    n[63] = 'n';
    n[64] = '\0';
    FC_EXPECT(!fc_file_entry_listed(n));  // skipped: does not fit FcDirEntry.name
}

static int s_closed_fds[8];
static int s_closed_fd_count;
static int s_closed_dirs;
static void close_fd(int fd) { s_closed_fds[s_closed_fd_count++] = fd; }
static void close_dir(void* d) {
    (void)d;
    s_closed_dirs++;
}

FC_TEST(table_four_files_one_dir) {
    FcFileTable t;
    fc_file_table_init(&t);
    int h[5];
    for (int i = 0; i < 4; i++) {
        h[i] = fc_file_table_add(&t, 100 + i, FC_FILE_READ);
        FC_EXPECT(h[i] >= 0);
        for (int j = 0; j < i; j++) FC_EXPECT(h[i] != h[j]);
    }
    FC_EXPECT_EQ_INT(fc_file_table_add(&t, 200, FC_FILE_READ), FcFileErrTooMany);
    int dummy;
    FC_EXPECT(fc_file_table_dir_free(&t));
    const int d = fc_file_table_add_dir(&t, &dummy);
    FC_EXPECT(d >= 0);
    FC_EXPECT(!fc_file_table_dir_free(&t));
    FC_EXPECT_EQ_INT(fc_file_table_add_dir(&t, &dummy), FcFileErrTooMany);
    FC_EXPECT(fc_file_table_get_dir(&t, d) == &dummy);
    FC_EXPECT(fc_file_table_get(&t, d) == NULL);           // a dir handle is not a file handle
    FC_EXPECT(fc_file_table_get_dir(&t, h[0]) == NULL);    // and the other way round
    FC_EXPECT_EQ_INT(fc_file_table_get(&t, h[2])->fd, 102);
    // Close one, open again: the old handle is dead even though the slot is reused.
    FC_EXPECT_EQ_INT(fc_file_table_remove(&t, h[1]), 101);
    FC_EXPECT_EQ_INT(fc_file_table_remove(&t, h[1]), -1);
    h[4] = fc_file_table_add(&t, 300, FC_FILE_WRITE);
    FC_EXPECT(h[4] >= 0 && h[4] != h[1]);
    FC_EXPECT(fc_file_table_get(&t, h[1]) == NULL);
    FC_EXPECT_EQ_INT(fc_file_table_get(&t, h[4])->flags, FC_FILE_WRITE);
    FC_EXPECT(fc_file_table_remove_dir(&t, d) == &dummy);
    FC_EXPECT(fc_file_table_remove_dir(&t, d) == NULL);
    FC_EXPECT(fc_file_table_get(&t, -1) == NULL);
    FC_EXPECT(fc_file_table_get(&t, 12345) == NULL);
    FC_EXPECT(fc_file_table_get_dir(&t, -4) == NULL);
}

FC_TEST(table_close_all) {
    FcFileTable t;
    fc_file_table_init(&t);
    s_closed_fd_count = 0;
    s_closed_dirs = 0;
    FC_EXPECT_EQ_INT(fc_file_table_close_all(&t, close_fd, close_dir), 0);  // nothing open: fine
    const int a = fc_file_table_add(&t, 7, FC_FILE_READ);
    const int b = fc_file_table_add(&t, 8, FC_FILE_WRITE);
    int dummy;
    const int d = fc_file_table_add_dir(&t, &dummy);
    FC_EXPECT_EQ_INT(fc_file_table_remove(&t, a), 7);
    FC_EXPECT_EQ_INT(fc_file_table_close_all(&t, close_fd, close_dir), 2);
    FC_EXPECT_EQ_INT(s_closed_fd_count, 1);
    FC_EXPECT_EQ_INT(s_closed_fds[0], 8);
    FC_EXPECT_EQ_INT(s_closed_dirs, 1);
    FC_EXPECT(fc_file_table_get(&t, b) == NULL);
    FC_EXPECT(fc_file_table_get_dir(&t, d) == NULL);
    // Everything is free again.
    for (int i = 0; i < 4; i++) FC_EXPECT(fc_file_table_add(&t, i, FC_FILE_READ) >= 0);
    FC_EXPECT(fc_file_table_add_dir(&t, &dummy) >= 0);
    FC_EXPECT_EQ_INT(fc_file_table_close_all(&t, close_fd, close_dir), 5);
    FC_EXPECT_EQ_INT(fc_file_table_close_all(&t, NULL, NULL), 0);
}

FC_TEST(table_generations_wrap) {
    FcFileTable t;
    fc_file_table_init(&t);
    t.next_gen = 0x0FFFFFFEu;
    const int a = fc_file_table_add(&t, 1, FC_FILE_READ);
    fc_file_table_remove(&t, a);
    const int b = fc_file_table_add(&t, 2, FC_FILE_READ);  // generation wraps to 1
    FC_EXPECT(a >= 0 && b >= 0);
    FC_EXPECT(fc_file_table_get(&t, b) != NULL);
    FC_EXPECT(fc_file_table_get(&t, a) == NULL);
}

static const FcTestCase k_cases[] = {
    FC_CASE(path_prefixes_and_roots), FC_CASE(path_empty_only_where_allowed), FC_CASE(path_total_length),
    FC_CASE(path_segments),           FC_CASE(path_characters),               FC_CASE(resolve_three_roots),
    FC_CASE(resolve_permissions),     FC_CASE(resolve_needs_a_sane_app),      FC_CASE(open_flags),
    FC_CASE(errno_mapping),           FC_CASE(io_limits),                     FC_CASE(directory_entries),
    FC_CASE(table_four_files_one_dir), FC_CASE(table_close_all),              FC_CASE(table_generations_wrap),
};
const FcTestSuite fc_api_suite_files = FC_SUITE("files", k_cases);
