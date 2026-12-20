/*
 * pos_link_names: request routing and input checks (protocol §1, §3).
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

#define POS_LINK_DIR_MAX 64
#define POS_LINK_SEG_MAX 48
#define POS_LINK_SEGS_MAX 4
#define POS_LINK_PATH_MAX (POS_LINK_SEGS_MAX * (POS_LINK_SEG_MAX + 1))
#define POS_LINK_ID_HEX 16  ///< pair_id / ota_id: 16 lower-case hex digits

bool pos_link_dir_valid(const char* dir);
bool pos_link_path_valid(const char* path);
/// Exactly `n` lower-case hex digits and nothing else.
bool pos_link_lowerhex_valid(const char* s, size_t n);

typedef enum {
    PosLinkGet = 0,
    PosLinkPost,
    PosLinkPut,
    PosLinkDelete,
} PosLinkMethod;

typedef enum {
    PosLinkRouteNone = 0,
    PosLinkRouteHello,
    PosLinkRoutePairRequest,
    PosLinkRoutePairConfirm,
    PosLinkRoutePairDelete,
    PosLinkRouteInfo,
    PosLinkRouteScreen,
    PosLinkRouteInput,
    PosLinkRouteApps,
    PosLinkRouteAppIcon,
    PosLinkRouteAppStagePut,
    PosLinkRouteAppCommit,
    PosLinkRouteAppStageDelete,
    PosLinkRouteAppDelete,
    PosLinkRouteAppLaunch,       ///< M5: POST apps/<dir>/launch
    PosLinkRouteAppStop,         ///< M5: POST apps/stop
    PosLinkRouteAppEnable,       ///< M5: POST apps/<dir>/enable
    PosLinkRouteLogs,
    PosLinkRouteLogEvents,
    PosLinkRouteOtaBegin,
    PosLinkRouteOtaPut,
    PosLinkRouteOtaApply,
    PosLinkRouteOtaDelete,
    PosLinkRouteReboot,
} PosLinkRouteId;

typedef enum {
    PosLinkRouteOk = 0,
    PosLinkRouteNotFound,  ///< 404
    PosLinkRouteBadName,   ///< 400: the shape matched but a name broke the rules
} PosLinkRouteResult;

typedef struct {
    PosLinkRouteId id;
    char dir[POS_LINK_DIR_MAX + 1];
    char path[POS_LINK_PATH_MAX + 1];
    char ota_id[POS_LINK_ID_HEX + 1];
} PosLinkRoute;

/// `uri` is the request target; anything from '?' on is ignored.
PosLinkRouteResult pos_link_route_parse(PosLinkMethod method, const char* uri, PosLinkRoute* out);
/// Whether a route needs the Bearer token (all but hello and pair request/confirm).
bool pos_link_route_needs_auth(PosLinkRouteId id);

/// Value of `key` in the query part of `uri` as an unsigned decimal. Returns
/// `def` (and true) when absent; false when present but not a number that fits.
bool pos_link_query_u32(const char* uri, const char* key, uint32_t def, uint32_t* out);

/// Parse an Authorization header value. True and `token` filled for
/// "Bearer <32 lower-case hex>" (scheme case-insensitive, surrounding blanks ok).
bool pos_link_bearer_parse(const char* value, uint8_t token[16]);

#ifdef __cplusplus
}
#endif
