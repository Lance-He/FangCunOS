#include "fc_link_names.h"

#include <string.h>

#define API_PREFIX "/api/v1/"

bool fc_link_is_probe(const void* buf, int n) {
    return buf != NULL && n == (int)FC_LINK_PROBE_LEN && memcmp(buf, FC_LINK_PROBE, FC_LINK_PROBE_LEN) == 0;
}

static bool dir_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

static bool seg_char(char c) { return dir_char(c) || c == '.'; }

/* Same characters as fc_apps_id_valid (the directory is the app id). */
static bool id_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
}

bool fc_link_dir_valid(const char* dir) {
    if (dir == NULL || dir[0] == '.') return false;
    size_t n = 0;
    for (; dir[n] != '\0'; n++) {
        if (n >= FC_LINK_DIR_MAX || !id_char(dir[n])) return false;
    }
    return n >= 3 && strstr(dir, "..") == NULL;
}

static bool seg_valid(const char* s, size_t n) {
    if (n == 0 || n > FC_LINK_SEG_MAX) return false;
    if ((n == 1 && s[0] == '.') || (n == 2 && s[0] == '.' && s[1] == '.')) return false;
    for (size_t i = 0; i < n; i++) {
        if (!seg_char(s[i])) return false;
    }
    return true;
}

bool fc_link_path_valid(const char* path) {
    if (path == NULL || path[0] == '\0') return false;
    int segs = 0;
    const char* p = path;
    for (;;) {
        const char* slash = strchr(p, '/');
        const size_t n = slash != NULL ? (size_t)(slash - p) : strlen(p);
        if (!seg_valid(p, n) || ++segs > FC_LINK_SEGS_MAX) return false;
        if (slash == NULL) return true;
        p = slash + 1;
    }
}

bool fc_link_lowerhex_valid(const char* s, size_t n) {
    if (s == NULL) return false;
    for (size_t i = 0; i < n; i++) {
        const char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return s[n] == '\0';
}

/* Split the path after the prefix into at most `max` segments, separated by '/'.
 * The last slot takes the whole remainder when `rest_last` is set. */
typedef struct {
    const char* p[4];
    size_t n[4];
    int count;
} Parts;

static void split(const char* s, size_t len, Parts* out) {
    out->count = 0;
    size_t start = 0;
    for (size_t i = 0; i <= len && out->count < 4; i++) {
        if (i == len || s[i] == '/') {
            out->p[out->count] = s + start;
            out->n[out->count] = i - start;
            out->count++;
            start = i + 1;
            if (out->count == 3 && i < len) {
                // Fourth part: the rest, slashes included (the stage path).
                out->p[3] = s + start;
                out->n[3] = len - start;
                out->count = 4;
                return;
            }
        }
    }
}

static bool is(const Parts* pt, int i, const char* word) {
    const size_t n = strlen(word);
    return pt->n[i] == n && memcmp(pt->p[i], word, n) == 0;
}

static bool copy_part(const Parts* pt, int i, char* out, size_t size) {
    if (pt->n[i] >= size) return false;
    memcpy(out, pt->p[i], pt->n[i]);
    out[pt->n[i]] = '\0';
    return true;
}

static FcLinkRouteResult route_apps(FcLinkMethod m, const Parts* pt, FcLinkRoute* out) {
    // pt[0] == "apps"
    if (pt->count == 1) {
        if (m != FcLinkGet) return FcLinkRouteNotFound;
        out->id = FcLinkRouteApps;
        return FcLinkRouteOk;
    }
    // M5: POST apps/stop is a command; "stop" stays a usable app directory for the
    // other methods (DELETE apps/stop removes an app named "stop").
    if (pt->count == 2 && m == FcLinkPost && is(pt, 1, "stop")) {
        out->id = FcLinkRouteAppStop;
        return FcLinkRouteOk;
    }
    FcLinkRouteId id = FcLinkRouteNone;
    if (pt->count == 2) {
        if (m == FcLinkDelete) id = FcLinkRouteAppDelete;
    } else if (pt->count == 3) {
        if (is(pt, 2, "icon") && m == FcLinkGet) id = FcLinkRouteAppIcon;
        if (is(pt, 2, "commit") && m == FcLinkPost) id = FcLinkRouteAppCommit;
        if (is(pt, 2, "launch") && m == FcLinkPost) id = FcLinkRouteAppLaunch;
        if (is(pt, 2, "enable") && m == FcLinkPost) id = FcLinkRouteAppEnable;
        if (is(pt, 2, "stage") && m == FcLinkDelete) id = FcLinkRouteAppStageDelete;
    } else if (pt->count == 4) {
        if (is(pt, 2, "stage") && m == FcLinkPut) id = FcLinkRouteAppStagePut;
    }
    if (id == FcLinkRouteNone) return FcLinkRouteNotFound;
    out->id = id;
    if (!copy_part(pt, 1, out->dir, sizeof(out->dir)) || !fc_link_dir_valid(out->dir)) return FcLinkRouteBadName;
    if (id == FcLinkRouteAppStagePut) {
        if (!copy_part(pt, 3, out->path, sizeof(out->path)) || !fc_link_path_valid(out->path)) {
            return FcLinkRouteBadName;
        }
    }
    return FcLinkRouteOk;
}

static FcLinkRouteResult route_ota(FcLinkMethod m, const Parts* pt, FcLinkRoute* out) {
    FcLinkRouteId id = FcLinkRouteNone;
    if (pt->count == 2 && is(pt, 1, "begin") && m == FcLinkPost) {
        out->id = FcLinkRouteOtaBegin;
        return FcLinkRouteOk;
    }
    if (pt->count == 2 && m == FcLinkPut) id = FcLinkRouteOtaPut;
    if (pt->count == 2 && m == FcLinkDelete) id = FcLinkRouteOtaDelete;
    if (pt->count == 3 && is(pt, 2, "apply") && m == FcLinkPost) id = FcLinkRouteOtaApply;
    if (id == FcLinkRouteNone) return FcLinkRouteNotFound;
    out->id = id;
    if (!copy_part(pt, 1, out->ota_id, sizeof(out->ota_id)) ||
        !fc_link_lowerhex_valid(out->ota_id, FC_LINK_ID_HEX)) {
        return FcLinkRouteBadName;
    }
    return FcLinkRouteOk;
}

FcLinkRouteResult fc_link_route_parse(FcLinkMethod m, const char* uri, FcLinkRoute* out) {
    if (out == NULL) return FcLinkRouteNotFound;
    memset(out, 0, sizeof(*out));
    if (uri == NULL) return FcLinkRouteNotFound;
    const size_t prefix = strlen(API_PREFIX);
    if (strncmp(uri, API_PREFIX, prefix) != 0) return FcLinkRouteNotFound;
    const char* s = uri + prefix;
    const char* q = strchr(s, '?');
    size_t len = q != NULL ? (size_t)(q - s) : strlen(s);
    if (len == 0) return FcLinkRouteNotFound;
    Parts pt;
    split(s, len, &pt);

    if (is(&pt, 0, "apps")) return route_apps(m, &pt, out);
    if (is(&pt, 0, "ota")) return route_ota(m, &pt, out);
    if (pt.count == 1) {
        static const struct {
            const char* word;
            FcLinkMethod m;
            FcLinkRouteId id;
        } k_single[] = {
            { "hello", FcLinkGet, FcLinkRouteHello },     { "info", FcLinkGet, FcLinkRouteInfo },
            { "screen", FcLinkGet, FcLinkRouteScreen },   { "input", FcLinkPost, FcLinkRouteInput },
            { "logs", FcLinkGet, FcLinkRouteLogs },       { "reboot", FcLinkPost, FcLinkRouteReboot },
            { "pair", FcLinkDelete, FcLinkRoutePairDelete },
        };
        for (size_t i = 0; i < sizeof(k_single) / sizeof(k_single[0]); i++) {
            if (is(&pt, 0, k_single[i].word) && m == k_single[i].m) {
                out->id = k_single[i].id;
                return FcLinkRouteOk;
            }
        }
        return FcLinkRouteNotFound;
    }
    if (pt.count == 2 && m == FcLinkPost && is(&pt, 0, "pair")) {
        if (is(&pt, 1, "request")) out->id = FcLinkRoutePairRequest;
        if (is(&pt, 1, "confirm")) out->id = FcLinkRoutePairConfirm;
        return out->id != FcLinkRouteNone ? FcLinkRouteOk : FcLinkRouteNotFound;
    }
    if (pt.count == 2 && m == FcLinkGet && is(&pt, 0, "logs") && is(&pt, 1, "events")) {
        out->id = FcLinkRouteLogEvents;
        return FcLinkRouteOk;
    }
    return FcLinkRouteNotFound;
}

bool fc_link_route_needs_auth(FcLinkRouteId id) {
    return !(id == FcLinkRouteHello || id == FcLinkRoutePairRequest || id == FcLinkRoutePairConfirm ||
             id == FcLinkRouteNone);
}

bool fc_link_query_u32(const char* uri, const char* key, uint32_t def, uint32_t* out) {
    if (out == NULL || key == NULL) return false;
    *out = def;
    if (uri == NULL) return true;
    const char* q = strchr(uri, '?');
    if (q == NULL) return true;
    const size_t klen = strlen(key);
    const char* p = q + 1;
    while (*p != '\0') {
        const char* amp = strchr(p, '&');
        const size_t n = amp != NULL ? (size_t)(amp - p) : strlen(p);
        if (n > klen && memcmp(p, key, klen) == 0 && p[klen] == '=') {
            const char* v = p + klen + 1;
            const size_t vn = n - klen - 1;
            if (vn == 0 || vn > 10) return false;
            uint64_t val = 0;
            for (size_t i = 0; i < vn; i++) {
                if (v[i] < '0' || v[i] > '9') return false;
                val = val * 10u + (uint64_t)(v[i] - '0');
            }
            if (val > 0xFFFFFFFFu) return false;
            *out = (uint32_t)val;
            return true;
        }
        if (amp == NULL) break;
        p = amp + 1;
    }
    return true;
}

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool fc_link_bearer_parse(const char* value, uint8_t token[16]) {
    if (value == NULL || token == NULL) return false;
    while (*value == ' ' || *value == '\t') value++;
    static const char k_scheme[] = "bearer";
    for (size_t i = 0; i < 6; i++) {
        char c = value[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != k_scheme[i]) return false;
    }
    value += 6;
    if (*value != ' ' && *value != '\t') return false;
    while (*value == ' ' || *value == '\t') value++;
    for (size_t i = 0; i < 16; i++) {
        const int hi = hexval(value[2 * i]);
        const int lo = hi < 0 ? -1 : hexval(value[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        token[i] = (uint8_t)((hi << 4) | lo);
    }
    value += 32;
    while (*value == ' ' || *value == '\t') value++;
    return *value == '\0';
}
