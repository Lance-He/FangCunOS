/*
 * pos_link_req: request bodies (cJSON) and the time-outs of the OTA and staging
 * sessions (protocol §3.2, §3.5, §3.6, §3.8). Pure C, host-tested.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POS_LINK_BODY_MAX 1024  ///< JSON request bodies

/// Copy `src` keeping printable ASCII; every other code point becomes '?'.
/// At most `max_chars` code points of the source are read. Returns the length.
size_t pos_link_printable(char* dst, size_t dst_size, const char* src, size_t max_chars);

/// {"host": "..."}: 1..32 code points. `host` (33 bytes) gets the printable copy.
bool pos_link_parse_pair_request(const char* body, size_t len, char host[33]);
/// {"pair_id": "<16 hex>", "code": "<6 digits>"}.
bool pos_link_parse_pair_confirm(const char* body, size_t len, char pair_id[17], char code[7]);

typedef enum {
    PosLinkInputKey = 1,
    PosLinkInputTap = 2,
} PosLinkInputKind;

typedef struct {
    PosLinkInputKind kind;
    int key;        ///< 1 left, 2 middle, 3 right (PosLinkKey values)
    bool long_press;
    int x, y;
} PosLinkInput;

/// {"kind":"key","key":"left|middle|right","long":false} or {"kind":"tap","x":..,"y":..}
/// with 0 <= x < w, 0 <= y < h.
bool pos_link_parse_input(const char* body, size_t len, int w, int h, PosLinkInput* out);

typedef struct {
    uint32_t size;      ///< UINT32_MAX when the request asked for more
    uint8_t sha256[32];
    char version[24];   ///< printable copy
} PosLinkOtaReq;

/// {"size": n >= 1, "sha256": "<64 hex>", "version": "<1..23 chars>"}.
bool pos_link_parse_ota_begin(const char* body, size_t len, PosLinkOtaReq* out);

/* ---- OTA session (one at a time) ---- */

#define POS_LINK_OTA_IDLE_MS (5u * 60u * 1000u)
#define POS_LINK_OTA_PROMPT_MS 60000u

typedef enum {
    PosLinkOtaIdle = 0,
    PosLinkOtaPrompt,   ///< begin request waiting for the user
    PosLinkOtaOpen,     ///< accepted, waiting for the PUT
    PosLinkOtaWriting,  ///< PUT in progress
    PosLinkOtaDone,     ///< image verified, waiting for apply
} PosLinkOtaState;

typedef struct {
    PosLinkOtaState state;
    char id[17];
    uint32_t size;
    uint32_t last_ms;
} PosLinkOta;

/// True when an open session (Open / Done) has had no activity for 5 min. A
/// Writing session is ended by its own request; a Prompt one by its 60 s.
bool pos_link_ota_idle(const PosLinkOta* o, uint32_t now_ms);
/// The session `id` names is this one and in one of the given states (bit mask
/// of 1 << PosLinkOtaState).
bool pos_link_ota_match(const PosLinkOta* o, const char* id, unsigned state_mask);

/* ---- staging sessions (one per app directory) ---- */

#define POS_LINK_STAGE_SLOTS 4
#define POS_LINK_STAGE_IDLE_MS (10u * 60u * 1000u)

typedef struct {
    bool used;
    char dir[65];
    int owner;         ///< paired-host slot of the computer that staged it
    uint32_t last_ms;
    uint8_t writers;   ///< PUTs in progress
    bool committing;
} PosLinkStageSlot;

typedef struct {
    PosLinkStageSlot s[POS_LINK_STAGE_SLOTS];
} PosLinkStages;

/// Start a PUT for `dir` by computer `owner`: -1 (409 busy) when another computer
/// is staging this directory, it is being committed, or every slot is taken.
int pos_link_stage_put_begin(PosLinkStages* t, const char* dir, int owner, uint32_t now_ms);
void pos_link_stage_put_end(PosLinkStages* t, int slot, uint32_t now_ms);
/// Claim `dir` for commit / discard (a slot is made if there is none, e.g. the
/// staging directory survived a restart): -1 busy (PUTs running, already
/// claimed, staged by another computer, or no free slot), else the slot.
/// Release with pos_link_stage_drop / pos_link_stage_unclaim.
int pos_link_stage_claim(PosLinkStages* t, const char* dir, int owner);
/// Give a claim back but keep the session (it expires 10 min from `now`), e.g.
/// after a manifest the computer can still fix.
void pos_link_stage_unclaim(PosLinkStages* t, int slot, uint32_t now_ms);
/// Drop the session of `slot`.
void pos_link_stage_drop(PosLinkStages* t, int slot);
/// A session idle for 10 min (no writer, not committing); its dir copied to
/// `dir` (65 bytes) and the slot dropped. False when there is none.
bool pos_link_stage_take_expired(PosLinkStages* t, uint32_t now_ms, char dir[65]);

#ifdef __cplusplus
}
#endif
