/*
 * fc_link_req: request bodies (cJSON) and the time-outs of the OTA and staging
 * sessions (protocol §3.2, §3.5, §3.6, §3.8). Pure C, host-tested.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FC_LINK_BODY_MAX 1024  ///< JSON request bodies

/// Copy `src` keeping printable ASCII; every other code point becomes '?'.
/// At most `max_chars` code points of the source are read. Returns the length.
size_t fc_link_printable(char* dst, size_t dst_size, const char* src, size_t max_chars);

/// {"host": "..."}: 1..32 code points. `host` (33 bytes) gets the printable copy.
bool fc_link_parse_pair_request(const char* body, size_t len, char host[33]);
/// {"pair_id": "<16 hex>", "code": "<6 digits>"}.
bool fc_link_parse_pair_confirm(const char* body, size_t len, char pair_id[17], char code[7]);

typedef enum {
    FcLinkInputKey = 1,
    FcLinkInputTap = 2,
} FcLinkInputKind;

typedef struct {
    FcLinkInputKind kind;
    int key;        ///< 1 left, 2 middle, 3 right (FcLinkKey values)
    bool long_press;
    int x, y;
} FcLinkInput;

/// {"kind":"key","key":"left|middle|right","long":false} or {"kind":"tap","x":..,"y":..}
/// with 0 <= x < w, 0 <= y < h.
bool fc_link_parse_input(const char* body, size_t len, int w, int h, FcLinkInput* out);

typedef struct {
    uint32_t size;      ///< UINT32_MAX when the request asked for more
    uint8_t sha256[32];
    char version[24];   ///< printable copy
} FcLinkOtaReq;

/// {"size": n >= 1, "sha256": "<64 hex>", "version": "<1..23 chars>"}.
bool fc_link_parse_ota_begin(const char* body, size_t len, FcLinkOtaReq* out);

/* ---- OTA session (one at a time) ---- */

#define FC_LINK_OTA_IDLE_MS (5u * 60u * 1000u)
#define FC_LINK_OTA_PROMPT_MS 60000u

typedef enum {
    FcLinkOtaIdle = 0,
    FcLinkOtaPrompt,   ///< begin request waiting for the user
    FcLinkOtaOpen,     ///< accepted, waiting for the PUT
    FcLinkOtaWriting,  ///< PUT in progress
    FcLinkOtaDone,     ///< image verified, waiting for apply
} FcLinkOtaState;

typedef struct {
    FcLinkOtaState state;
    char id[17];
    uint32_t size;
    uint32_t last_ms;
} FcLinkOta;

/// True when an open session (Open / Done) has had no activity for 5 min. A
/// Writing session is ended by its own request; a Prompt one by its 60 s.
bool fc_link_ota_idle(const FcLinkOta* o, uint32_t now_ms);
/// The session `id` names is this one and in one of the given states (bit mask
/// of 1 << FcLinkOtaState).
bool fc_link_ota_match(const FcLinkOta* o, const char* id, unsigned state_mask);

/* ---- staging sessions (one per app directory) ---- */

#define FC_LINK_STAGE_SLOTS 4
#define FC_LINK_STAGE_IDLE_MS (10u * 60u * 1000u)

typedef struct {
    bool used;
    char dir[65];
    int owner;         ///< paired-host slot of the computer that staged it
    uint32_t last_ms;
    uint8_t writers;   ///< PUTs in progress
    bool committing;
    bool staged;       ///< a PUT has used this session (not just a claim)
} FcLinkStageSlot;

typedef struct {
    FcLinkStageSlot s[FC_LINK_STAGE_SLOTS];
} FcLinkStages;

/// Start a PUT for `dir` by computer `owner`: -1 (409 busy) when another computer
/// is staging this directory, it is being committed, or every slot is taken.
int fc_link_stage_put_begin(FcLinkStages* t, const char* dir, int owner, uint32_t now_ms);
void fc_link_stage_put_end(FcLinkStages* t, int slot, uint32_t now_ms);
/// Claim `dir` for commit / discard (a slot is made if there is none, e.g. the
/// staging directory survived a restart): -1 busy (PUTs running, already
/// claimed, staged by another computer, or no free slot), else the slot.
/// Release with fc_link_stage_drop / fc_link_stage_unclaim.
int fc_link_stage_claim(FcLinkStages* t, const char* dir, int owner);
/// Give a claim back but keep the session (it expires 10 min from `now`), e.g.
/// after a manifest the computer can still fix.
void fc_link_stage_unclaim(FcLinkStages* t, int slot, uint32_t now_ms);
/// Drop the session of `slot`.
void fc_link_stage_drop(FcLinkStages* t, int slot);
/// End a claim that only guarded something else (uninstall): a session made by
/// the claim itself is dropped; one that has staged files is kept, as unclaim.
/// (0.6.2: uninstall used unclaim, so every uninstall held a slot for 10 min.)
void fc_link_stage_release(FcLinkStages* t, int slot, uint32_t now_ms);
/// A session idle for 10 min (no writer, not committing); its dir copied to
/// `dir` (65 bytes) and the slot dropped. False when there is none.
bool fc_link_stage_take_expired(FcLinkStages* t, uint32_t now_ms, char dir[65]);

#ifdef __cplusplus
}
#endif
