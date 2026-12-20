/*
 * pos_apps_scan: see pos_apps_scan.h.
 */
#include "pos_apps_scan.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cJSON.h"
#include "pos_svc_util.h"

#define PATH_MAX_LEN 192

bool pos_apps_parse_api(const char* text, int* major, int* minor) {
    if (text == NULL) return false;
    int part[2] = { 0, 0 };
    int idx = 0;
    int digits = 0;
    for (const char* p = text;; p++) {
        if (*p >= '0' && *p <= '9') {
            if (digits >= 4) return false;
            part[idx] = part[idx] * 10 + (*p - '0');
            digits++;
        } else if (*p == '.' && idx == 0 && digits > 0) {
            idx = 1;
            digits = 0;
        } else if (*p == '\0' && idx == 1 && digits > 0) {
            break;
        } else {
            return false;
        }
    }
    if (major != NULL) *major = part[0];
    if (minor != NULL) *minor = part[1];
    return true;
}

bool pos_apps_id_valid(const char* id) {
    if (id == NULL) return false;
    const size_t n = strlen(id);
    if (n < 3 || n > POS_APPS_ID_MAX) return false;
    for (size_t i = 0; i < n; i++) {
        const char c = id[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

static bool entry_valid(const char* e) {
    if (e == NULL || e[0] == '\0' || strlen(e) > POS_APPS_ENTRY_MAX) return false;
    if (strchr(e, '/') != NULL || strchr(e, '\\') != NULL || strstr(e, "..") != NULL) return false;
    return true;
}

static bool displayable(const PosAppsEnv* env, const char* s) {
    if (s == NULL || s[0] == '\0') return false;
    if (strlen(s) > POS_APPS_NAME_MAX) return false;
    return env == NULL || env->has_glyphs == NULL || env->has_glyphs(s);
}

// Display name per spec §6.4: zh if the font has every glyph, else en, else id.
// False when "name" is missing or has the wrong shape (manifest broken).
static bool choose_name(const cJSON* name, const PosAppsEnv* env, const char* id, char* out, size_t out_size) {
    const char* chosen = NULL;
    if (cJSON_IsString(name)) {
        if (displayable(env, name->valuestring)) chosen = name->valuestring;
    } else if (cJSON_IsObject(name)) {
        const cJSON* zh = cJSON_GetObjectItemCaseSensitive(name, "zh");
        const cJSON* en = cJSON_GetObjectItemCaseSensitive(name, "en");
        if ((zh != NULL && !cJSON_IsString(zh)) || (en != NULL && !cJSON_IsString(en))) return false;
        if (zh == NULL && en == NULL) return false;
        if (zh != NULL && displayable(env, zh->valuestring)) {
            chosen = zh->valuestring;
        } else if (en != NULL && en->valuestring[0] != '\0' && strlen(en->valuestring) <= POS_APPS_NAME_MAX) {
            chosen = en->valuestring;
        }
    } else {
        return false;
    }
    pos_utf8_copy(out, out_size, chosen != NULL ? chosen : id);
    return true;
}

// Optional integer field in [lo, hi]; *ok cleared on a wrong type or range.
static int int_field(const cJSON* root, const char* key, int def, int lo, int hi, bool* ok) {
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (item == NULL) return def;
    if (!cJSON_IsNumber(item)) {
        *ok = false;
        return def;
    }
    const double v = item->valuedouble;
    if (v != (double)(int)v || v < lo || v > hi) {
        *ok = false;
        return def;
    }
    return (int)v;
}

static bool parse_crc(const cJSON* item, uint32_t* out) {
    if (cJSON_IsNumber(item)) {
        const double v = item->valuedouble;
        if (v < 0 || v > 4294967295.0 || v != (double)(uint32_t)v) return false;
        *out = (uint32_t)v;
        return true;
    }
    if (!cJSON_IsString(item)) return false;
    const char* s = item->valuestring;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    const size_t n = strlen(s);
    if (n == 0 || n > 8) return false;
    uint32_t v = 0;
    for (size_t i = 0; i < n; i++) {
        const char c = s[i];
        uint32_t d;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
        else return false;
        v = (v << 4) | d;
    }
    *out = v;
    return true;
}

static void fail(PosAppRecord* out, const char* reason) {
    if (!out->runnable) return;  // keep the first reason
    out->runnable = false;
    pos_utf8_copy(out->reason, sizeof(out->reason), reason);
}

// M4: a failure of the manifest itself (not of what it asks for): PicoLink's commit
// refuses such a package (pos_apps_validate_dir).
static void fail_bad(PosAppRecord* out, const char* reason) {
    out->manifest_bad = true;
    fail(out, reason);
}

void pos_apps_check_manifest(const char* json, size_t len, const char* dir, const PosAppsEnv* env,
                             PosAppRecord* out) {
    memset(out, 0, sizeof(*out));
    pos_utf8_copy(out->dir, sizeof(out->dir), dir);
    pos_utf8_copy(out->id, sizeof(out->id), dir);
    pos_utf8_copy(out->name, sizeof(out->name), dir);
    strcpy(out->entry, "app.elf");
    out->stack_kb = POS_APPS_STACK_KB_DEFAULT;
    out->heap_kb = POS_APPS_HEAP_KB_DEFAULT;
    out->runnable = true;

    cJSON* root = json != NULL ? cJSON_ParseWithLength(json, len) : NULL;
    if (root == NULL || !cJSON_IsObject(root)) {
        fail_bad(out, POS_APPS_REASON_BROKEN);
        cJSON_Delete(root);
        return;
    }

    // Display name first, so even a rejected app shows something better than its directory.
    const cJSON* id_item = cJSON_GetObjectItemCaseSensitive(root, "id");
    const char* id = cJSON_IsString(id_item) ? id_item->valuestring : NULL;
    const bool id_ok = pos_apps_id_valid(id) && dir != NULL && strcmp(id, dir) == 0;
    char name[POS_APPS_NAME_MAX + 1];
    const bool name_ok = choose_name(cJSON_GetObjectItemCaseSensitive(root, "name"), env,
                                     id_ok ? id : out->dir, name, sizeof(name));
    if (name_ok) pos_utf8_copy(out->name, sizeof(out->name), name);

    const cJSON* manifest = cJSON_GetObjectItemCaseSensitive(root, "manifest");
    if (!cJSON_IsNumber(manifest) || manifest->valuedouble != 1.0) fail_bad(out, POS_APPS_REASON_MANIFEST_VERSION);

    if (!id_ok) fail_bad(out, POS_APPS_REASON_ID_MISMATCH);
    if (!name_ok) fail_bad(out, POS_APPS_REASON_BROKEN);

    const cJSON* version = cJSON_GetObjectItemCaseSensitive(root, "version");
    if (!cJSON_IsString(version) || strlen(version->valuestring) > sizeof(out->version) - 1) {
        fail_bad(out, POS_APPS_REASON_BROKEN);
    } else {
        strcpy(out->version, version->valuestring);
    }

    const cJSON* target = cJSON_GetObjectItemCaseSensitive(root, "target");
    if (!cJSON_IsString(target) || strcmp(target->valuestring, "read_pico") != 0) fail(out, POS_APPS_REASON_TARGET);

    const cJSON* api = cJSON_GetObjectItemCaseSensitive(root, "api");
    int major = 0, minor = 0;
    if (!cJSON_IsString(api) || !pos_apps_parse_api(api->valuestring, &major, &minor)) {
        fail_bad(out, POS_APPS_REASON_BROKEN);
    } else {
        const int fw_major = env != NULL ? env->api_major : 0;
        const int fw_minor = env != NULL ? env->api_minor : 0;
        if (major > fw_major || (major == fw_major && minor > fw_minor)) {
            fail(out, POS_APPS_REASON_NEED_SYSTEM);
        } else if (major < fw_major) {
            fail(out, POS_APPS_REASON_APP_TOO_OLD);
        }
    }

    const cJSON* entry = cJSON_GetObjectItemCaseSensitive(root, "entry");
    if (entry != NULL) {
        if (!cJSON_IsString(entry) || !entry_valid(entry->valuestring)) {
            fail_bad(out, POS_APPS_REASON_BROKEN);
        } else {
            strcpy(out->entry, entry->valuestring);
        }
    }

    bool ok = true;
    out->stack_kb = (uint16_t)int_field(root, "stack_kb", POS_APPS_STACK_KB_DEFAULT, POS_APPS_STACK_KB_MIN,
                                        POS_APPS_STACK_KB_MAX, &ok);
    out->heap_kb = (uint16_t)int_field(root, "heap_kb", POS_APPS_HEAP_KB_DEFAULT, POS_APPS_HEAP_KB_MIN,
                                       POS_APPS_HEAP_KB_MAX, &ok);
    const cJSON* size = cJSON_GetObjectItemCaseSensitive(root, "elf_size");
    if (size != NULL) {
        if (!cJSON_IsNumber(size) || size->valuedouble < 0 || size->valuedouble > 4294967295.0 ||
            size->valuedouble != (double)(uint32_t)size->valuedouble) {
            ok = false;
        } else {
            out->has_elf_size = true;
            out->elf_size = (uint32_t)size->valuedouble;
        }
    }
    const cJSON* crc = cJSON_GetObjectItemCaseSensitive(root, "elf_crc32");
    if (crc != NULL) {
        if (parse_crc(crc, &out->elf_crc32)) {
            out->has_elf_crc32 = true;
        } else {
            ok = false;
        }
    }
    // M5: "permissions": ["files.shared", ...]. Unknown names (and anything that is
    // not an array of strings) grant nothing; they never reject the app.
    const cJSON* perms = cJSON_GetObjectItemCaseSensitive(root, "permissions");
    if (cJSON_IsArray(perms)) {
        const cJSON* p = NULL;
        cJSON_ArrayForEach(p, perms) {
            if (cJSON_IsString(p) && strcmp(p->valuestring, POS_APPS_PERM_NAME_FILES_SHARED) == 0) {
                out->perms |= POS_APPS_PERM_FILES_SHARED;
            }
        }
    }
    // "icon": {"file": "icon.g4", "size": 96, "crc32": "..."}. A bad declaration
    // only costs the icon (the default one is drawn), not the app.
    const cJSON* icon = cJSON_GetObjectItemCaseSensitive(root, "icon");
    if (icon != NULL) {
        out->icon_declared = true;
        const cJSON* file = cJSON_GetObjectItemCaseSensitive(icon, "file");
        const cJSON* isz = cJSON_GetObjectItemCaseSensitive(icon, "size");
        const cJSON* icrc = cJSON_GetObjectItemCaseSensitive(icon, "crc32");
        out->icon_meta_ok = cJSON_IsObject(icon) && cJSON_IsString(file) && strcmp(file->valuestring, "icon.g4") == 0 &&
                            cJSON_IsNumber(isz) && isz->valuedouble == (double)POS_APPS_ICON_SIZE && icrc != NULL &&
                            parse_crc(icrc, &out->icon_crc32);
    }
    if (!ok) fail_bad(out, POS_APPS_REASON_BROKEN);
    cJSON_Delete(root);
}

void pos_apps_resolve_icon(PosAppRecord* rec, long icon_file_size) {
    const bool size_ok = icon_file_size == (long)POS_APPS_ICON_BYTES;
    if (rec->icon_declared) {
        rec->has_icon = rec->icon_meta_ok && size_ok;
        rec->icon_check_crc = rec->has_icon;
    } else {
        rec->has_icon = size_ok;
        rec->icon_check_crc = false;
    }
}

void pos_apps_bad_icons_init(PosAppsBadIcons* list) { memset(list, 0, sizeof(*list)); }

bool pos_apps_bad_icons_has(const PosAppsBadIcons* list, const char* dir, uint32_t crc32) {
    if (list == NULL || dir == NULL) return false;
    for (int i = 0; i < list->count; i++) {
        if (list->item[i].crc32 == crc32 && strcmp(list->item[i].dir, dir) == 0) return true;
    }
    return false;
}

void pos_apps_bad_icons_add(PosAppsBadIcons* list, const char* dir, uint32_t crc32) {
    if (list == NULL || dir == NULL || pos_apps_bad_icons_has(list, dir, crc32)) return;
    if (list->count == POS_APPS_BAD_ICONS_MAX) {
        memmove(&list->item[0], &list->item[1], sizeof(list->item[0]) * (POS_APPS_BAD_ICONS_MAX - 1));
        list->count--;
    }
    pos_utf8_copy(list->item[list->count].dir, sizeof(list->item[0].dir), dir);
    list->item[list->count].crc32 = crc32;
    list->count++;
}

/* ---- Directory scan ---- */

static long file_size(const char* path) {
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return -1;
    return (long)st.st_size;
}

// "<a>/<b>/<c>"; false when it does not fit.
static bool join3(char* out, size_t n, const char* a, const char* b, const char* c) {
    const int len = snprintf(out, n, "%s/%s/%s", a, b, c);
    return len >= 0 && (size_t)len < n;
}

void pos_apps_scan_one(const char* apps_dir, const char* dir, const PosAppsEnv* env, PosAppRecord* out) {
    char path[PATH_MAX_LEN];
    FILE* f = join3(path, sizeof(path), apps_dir, dir, "manifest.json") ? fopen(path, "rb") : NULL;
    if (f == NULL) {
        memset(out, 0, sizeof(*out));
        pos_utf8_copy(out->dir, sizeof(out->dir), dir);
        pos_utf8_copy(out->id, sizeof(out->id), dir);
        pos_utf8_copy(out->name, sizeof(out->name), dir);
        strcpy(out->entry, "app.elf");
        out->stack_kb = POS_APPS_STACK_KB_DEFAULT;
        out->heap_kb = POS_APPS_HEAP_KB_DEFAULT;
        pos_utf8_copy(out->reason, sizeof(out->reason), POS_APPS_REASON_NO_MANIFEST);
        out->manifest_bad = true;
        return;
    }
    char* buf = malloc(POS_APPS_MANIFEST_MAX_BYTES + 1);
    size_t got = 0;
    bool too_big = false;
    if (buf != NULL) {
        got = fread(buf, 1, POS_APPS_MANIFEST_MAX_BYTES + 1, f);
        too_big = got > POS_APPS_MANIFEST_MAX_BYTES;
    }
    fclose(f);
    if (buf == NULL || too_big) {
        pos_apps_check_manifest(NULL, 0, dir, env, out);
    } else {
        pos_apps_check_manifest(buf, got, dir, env, out);
    }
    free(buf);

    if (out->runnable) {
        const long size = join3(path, sizeof(path), apps_dir, dir, out->entry) ? file_size(path) : -1;
        if (size <= 0) fail(out, POS_APPS_REASON_NO_ELF);
    }
    pos_apps_resolve_icon(out, join3(path, sizeof(path), apps_dir, dir, "icon.g4") ? file_size(path) : -1);
}

static int compare_records(const void* a, const void* b) {
    const PosAppRecord* ra = a;
    const PosAppRecord* rb = b;
    const int c = strcmp(ra->name, rb->name);  // strcmp compares as unsigned char: UTF-8 byte order
    if (c != 0) return c;
    const int d = strcmp(ra->id, rb->id);
    if (d != 0) return d;
    return strcmp(ra->dir, rb->dir);
}

void pos_apps_sort(PosAppRecord* recs, int n) {
    if (recs == NULL || n < 2) return;
    qsort(recs, (size_t)n, sizeof(recs[0]), compare_records);
}

int pos_apps_scan_dir(const char* apps_dir, const PosAppsEnv* env, PosAppRecord* out, int max, int* skipped) {
    if (skipped != NULL) *skipped = 0;
    if (apps_dir == NULL || out == NULL || max < 0) return -1;
    DIR* d = opendir(apps_dir);
    if (d == NULL) return -1;
    int n = 0;
    struct dirent* de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') continue;
        char path[PATH_MAX_LEN];
        const int len = snprintf(path, sizeof(path), "%s/%s", apps_dir, de->d_name);
        if (len < 0 || (size_t)len >= sizeof(path)) continue;
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        if (n >= max) {
            if (skipped != NULL) (*skipped)++;
            continue;
        }
        pos_apps_scan_one(apps_dir, de->d_name, env, &out[n]);
        n++;
    }
    closedir(d);
    pos_apps_sort(out, n);
    return n;
}

/* ---- M5: data directory removal ---- */

bool pos_apps_is_dir(const char* path) {
    struct stat st;
    return path != NULL && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

// One entry at a time, with the directory closed while it is removed: deleting
// while readdir() walks the same directory is not safe on every file system.
static bool first_entry(const char* path, char* name, size_t size) {
    DIR* d = opendir(path);
    if (d == NULL) return false;
    bool found = false;
    struct dirent* de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        found = strlen(de->d_name) < size;
        if (found) strcpy(name, de->d_name);
        break;
    }
    closedir(d);
    return found;
}

static int remove_tree(const char* path, int depth) {
    struct stat st;
    if (stat(path, &st) != 0) return 0;   // nothing there
    if (!S_ISDIR(st.st_mode)) return unlink(path) == 0 ? 0 : -1;
    if (depth > 8) return -1;
    char name[128];
    while (first_entry(path, name, sizeof(name))) {
        char child[PATH_MAX_LEN];
        const int n = snprintf(child, sizeof(child), "%s/%s", path, name);
        if (n < 0 || (size_t)n >= sizeof(child) || remove_tree(child, depth + 1) != 0) return -1;
    }
    return rmdir(path) == 0 ? 0 : -1;
}

int pos_apps_remove_tree(const char* path) {
    if (path == NULL || path[0] == '\0') return -1;
    return remove_tree(path, 0);
}
