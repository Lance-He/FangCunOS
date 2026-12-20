/*
 * pos_apps_scan: manifest validation and the scan of /sdcard/PicoOS/apps
 * (M2 spec §6.4). Pure C with stdio / dirent / cJSON; host-tested, including a
 * whole scan of a temporary directory.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POS_APPS_MAX 64
#define POS_APPS_ID_MAX 64
#define POS_APPS_NAME_MAX 64
#define POS_APPS_ENTRY_MAX 64
#define POS_APPS_MANIFEST_MAX_BYTES 16384
#define POS_APPS_ICON_SIZE 96                ///< icon.g4 is 96 x 96
#define POS_APPS_ICON_BYTES 4608
#define POS_APPS_ELF_MAX_BYTES (2u * 1024u * 1024u)

#define POS_APPS_STACK_KB_DEFAULT 8
#define POS_APPS_STACK_KB_MIN 4
#define POS_APPS_STACK_KB_MAX 32
#define POS_APPS_HEAP_KB_DEFAULT 512
#define POS_APPS_HEAP_KB_MIN 16
#define POS_APPS_HEAP_KB_MAX 3072

/* User-facing reasons (spec §6.4 table). */
#define POS_APPS_REASON_NO_MANIFEST "清单缺失"
#define POS_APPS_REASON_BROKEN "清单损坏"
#define POS_APPS_REASON_MANIFEST_VERSION "清单版本不支持"
#define POS_APPS_REASON_ID_MISMATCH "清单与目录不符"
#define POS_APPS_REASON_TARGET "不是本机型"
#define POS_APPS_REASON_NEED_SYSTEM "需要升级系统"
#define POS_APPS_REASON_APP_TOO_OLD "应用过旧"
#define POS_APPS_REASON_NO_ELF "缺少程序文件"

typedef struct {
    char dir[POS_APPS_ID_MAX + 1];       ///< directory name (cut to 64 bytes)
    char id[POS_APPS_ID_MAX + 1];        ///< manifest id when valid, else the directory name
    char name[POS_APPS_NAME_MAX + 1];    ///< display name, already chosen
    char version[24];
    bool runnable;
    char reason[48];                     ///< "" when runnable
    bool has_icon;                       ///< see pos_apps_resolve_icon()
    bool icon_declared;                  ///< manifest has an "icon" key (M2.1 spec §3.2)
    bool icon_meta_ok;                   ///< ... and it is {file "icon.g4", size 96, crc32}
    bool icon_check_crc;                 ///< check icon_crc32 on the first load
    uint32_t icon_crc32;
    bool icon_crc_ok;                    ///< runtime (pos_apps.c): CRC already checked and right
    char entry[POS_APPS_ENTRY_MAX + 1];  ///< program file name inside the directory
    uint16_t stack_kb;
    uint16_t heap_kb;
    bool has_elf_size;
    uint32_t elf_size;
    bool has_elf_crc32;
    uint32_t elf_crc32;
    bool manifest_bad;                   ///< M4: missing, unparsable or structurally wrong manifest
                                         ///< (清单缺失 / 清单损坏 / 清单版本不支持 / 清单与目录不符)
    uint32_t perms;                      ///< M5: "permissions" as POS_APPS_PERM_* bits (unknown names ignored)
} PosAppRecord;

/* M5 (spec §3.1): manifest "permissions": ["files.shared"]. The bit values are the
 * POS_APP_PERM_* of include_sys/pos_services_app.h (checked in pos_loader.c). */
#define POS_APPS_PERM_FILES_SHARED 0x01u
#define POS_APPS_PERM_NAME_FILES_SHARED "files.shared"

typedef bool (*PosAppsHasGlyphsFn)(const char* utf8);

typedef struct {
    int api_major;                       ///< firmware API version
    int api_minor;
    PosAppsHasGlyphsFn has_glyphs;       ///< NULL: every string counts as displayable
} PosAppsEnv;

/// "major.minor" with decimal numbers only. False otherwise.
bool pos_apps_parse_api(const char* text, int* major, int* minor);

/// True for 3..64 characters out of a-z 0-9 . _ -
bool pos_apps_id_valid(const char* id);

/// Validate one manifest (JSON text, need not be NUL-terminated). Fills `out`
/// except has_icon; the entry file is not looked at. `dir` is the directory name.
void pos_apps_check_manifest(const char* json, size_t len, const char* dir, const PosAppsEnv* env,
                             PosAppRecord* out);

/// Icon rule (M2.1 spec §3.3), given the size of <dir>/icon.g4 (-1: missing):
///   manifest declares "icon": an icon only if the declaration is valid and the
///     file is exactly POS_APPS_ICON_BYTES; its CRC is checked on first load;
///   no declaration (M2 package): a POS_APPS_ICON_BYTES icon.g4 is used as is, no CRC.
void pos_apps_resolve_icon(PosAppRecord* rec, long icon_file_size);

/// Icons whose CRC failed during this run (M2.1 spec §3.3), keyed by directory
/// and declared CRC, so a repacked app gets checked again.
#define POS_APPS_BAD_ICONS_MAX 64
typedef struct {
    int count;
    struct {
        char dir[POS_APPS_ID_MAX + 1];
        uint32_t crc32;
    } item[POS_APPS_BAD_ICONS_MAX];
} PosAppsBadIcons;

void pos_apps_bad_icons_init(PosAppsBadIcons* list);
/// Remember a failed icon. When full, the oldest entry is dropped.
void pos_apps_bad_icons_add(PosAppsBadIcons* list, const char* dir, uint32_t crc32);
bool pos_apps_bad_icons_has(const PosAppsBadIcons* list, const char* dir, uint32_t crc32);

/// Scan `apps_dir`: one record per subdirectory (names starting with '.' are
/// skipped), at most `max`; the rest are counted in *skipped. Sorted. Returns the
/// number of records, or -1 if the directory cannot be opened.
int pos_apps_scan_dir(const char* apps_dir, const PosAppsEnv* env, PosAppRecord* out, int max, int* skipped);

/// One directory: manifest, program file and icon, as the scan does it. M4: also
/// PicoLink's commit check (pos_apps_validate_dir). A missing manifest gives
/// runnable = false, reason 清单缺失, manifest_bad = true.
void pos_apps_scan_one(const char* apps_dir, const char* dir, const PosAppsEnv* env, PosAppRecord* out);

/// Sort by display name (UTF-8 byte order), then id.
void pos_apps_sort(PosAppRecord* recs, int n);

/// M5: true if `path` is a directory.
bool pos_apps_is_dir(const char* path);
/// M5: delete `path` and everything under it (the app data directory, spec §6.2).
/// 0 when it is gone (or was never there), -1 when something could not be removed.
/// Symbolic links are not followed (FAT has none). At most 8 levels deep.
int pos_apps_remove_tree(const char* path);

#ifdef __cplusplus
}
#endif
