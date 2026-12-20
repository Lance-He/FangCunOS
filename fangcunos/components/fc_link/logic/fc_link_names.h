/*
 * fc_link_names: request routing and input checks (protocol §1, §3).
 *   - app directory  = the app id: [a-z0-9._-]{3,64}, not starting with '.', no ".."
 *   - file path      1..4 segments of [A-Za-z0-9._-]{1,48}, never "." or ".."
 *   - query values   ?after=<u32>&wait=<ms>&old=1
 *   - Authorization  "Bearer <32 lower-case hex>"
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FC_LINK_DIR_MAX 64
#define FC_LINK_SEG_MAX 48
#define FC_LINK_SEGS_MAX 4
#define FC_LINK_PATH_MAX (FC_LINK_SEGS_MAX * (FC_LINK_SEG_MAX + 1))
#define FC_LINK_ID_HEX 16  ///< pair_id / ota_id: 16 lower-case hex digits

bool fc_link_dir_valid(const char* dir);
bool fc_link_path_valid(const char* path);
/// Exactly `n` lower-case hex digits and nothing else.
bool fc_link_lowerhex_valid(const char* s, size_t n);

typedef enum {
    FcLinkGet = 0,
    FcLinkPost,
    FcLinkPut,
    FcLinkDelete,
} FcLinkMethod;

typedef enum {
    FcLinkRouteNone = 0,
    FcLinkRouteHello,
    FcLinkRoutePairRequest,
    FcLinkRoutePairConfirm,
    FcLinkRoutePairDelete,
    FcLinkRouteInfo,
    FcLinkRouteScreen,
    FcLinkRouteInput,
    FcLinkRouteApps,
    FcLinkRouteAppIcon,
    FcLinkRouteAppStagePut,
    FcLinkRouteAppCommit,
    FcLinkRouteAppStageDelete,
    FcLinkRouteAppDelete,
    FcLinkRouteAppLaunch,       ///< M5: POST apps/<dir>/launch
    FcLinkRouteAppStop,         ///< M5: POST apps/stop
    FcLinkRouteAppEnable,       ///< M5: POST apps/<dir>/enable
    FcLinkRouteLogs,
    FcLinkRouteLogEvents,
    FcLinkRouteOtaBegin,
    FcLinkRouteOtaPut,
    FcLinkRouteOtaApply,
    FcLinkRouteOtaDelete,
    FcLinkRouteReboot,
} FcLinkRouteId;

typedef enum {
    FcLinkRouteOk = 0,
    FcLinkRouteNotFound,  ///< 404
    FcLinkRouteBadName,   ///< 400: the shape matched but a name broke the rules
} FcLinkRouteResult;

typedef struct {
    FcLinkRouteId id;
    char dir[FC_LINK_DIR_MAX + 1];
    char path[FC_LINK_PATH_MAX + 1];
    char ota_id[FC_LINK_ID_HEX + 1];
} FcLinkRoute;

/// `uri` is the request target; anything from '?' on is ignored.
FcLinkRouteResult fc_link_route_parse(FcLinkMethod method, const char* uri, FcLinkRoute* out);
/// Whether a route needs the Bearer token (all but hello and pair request/confirm).
bool fc_link_route_needs_auth(FcLinkRouteId id);

/// Value of `key` in the query part of `uri` as an unsigned decimal. Returns
/// `def` (and true) when absent; false when present but not a number that fits.
bool fc_link_query_u32(const char* uri, const char* key, uint32_t def, uint32_t* out);

/// Parse an Authorization header value. True and `token` filled for
/// "Bearer <32 lower-case hex>" (scheme case-insensitive, surrounding blanks ok).
bool fc_link_bearer_parse(const char* value, uint8_t token[16]);

/// UDP discovery probe (protocol §2): exactly these bytes, no NUL. Renamed from
/// "PICOLINK?" (9 bytes) in FangCunOS 0.6.0; the length always comes from the text.
#define FC_LINK_PROBE "FCLINK?"
#define FC_LINK_PROBE_LEN (sizeof(FC_LINK_PROBE) - 1)

/// Whether a received datagram of `n` bytes is the discovery probe.
bool fc_link_is_probe(const void* buf, int n);

#ifdef __cplusplus
}
#endif
