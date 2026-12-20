/*
 * Pure parts of the FCLink system side (M4, docs/03_design/M4_FCLink_设计.md
 * §4.2/§4.3, contract include_sys/fc_link_sys.h). No ESP-IDF, no FreeRTOS:
 * host-tested by test_host/fc_link_logic_test.c. The locks are the callers'.
 *
 *   log lines   ESP_LOG text -> level, tag, text (colour codes stripped)
 *   log ring    fixed-size lines with sequence numbers, oldest overwritten
 *   prompts     the one device prompt (pairing code / OTA confirmation) and its answer
 *   inject      the queue of remote key presses and taps for the input thread
 *   OTA         precondition order, progress tenths, image name, crash counter
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fc_input_logic.h"
#include "fc_link_sys.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Log lines ---- */

/// Parse one esp_log output ("\033[0;32mI (1234) tag: text\033[0m\n"): colour
/// codes are removed, the level letter and the tag split off, the newline and
/// other control characters dropped (tabs become spaces), the text cut on a UTF-8
/// boundary. Without the "L (time) tag: " prefix: level '?', tag "", the whole
/// text. Fills level, tag and text of `out` (not seq / ms).
/// `buf` is a NUL-terminated string that is cleaned in place (it only gets
/// shorter), so the log hook needs no second buffer on the logging task's stack.
void fc_logline_parse(char* buf, FcLogLine* out);

/* ---- Log ring ---- */

typedef struct {
    FcLogLine* lines;   ///< `cap` slots, owned by the caller
    uint32_t cap;
    uint32_t next_seq;   ///< seq of the next line; the newest stored line is next_seq - 1
} FcLogRing;

void fc_logring_reset(FcLogRing* r, FcLogLine* storage, uint32_t cap);
/// Store a line (its seq is assigned here, 1, 2, 3 ...), overwriting the oldest.
uint32_t fc_logring_push(FcLogRing* r, const FcLogLine* line);
/// Seq of the newest line, 0 when empty.
uint32_t fc_logring_newest(const FcLogRing* r);
/// Copy up to `max` lines with seq > after, oldest first. `dropped` (may be NULL)
/// gets how many of the lines after `after` were overwritten already.
int fc_logring_copy(const FcLogRing* r, uint32_t after, FcLogLine* out, int max, uint32_t* dropped);

/* ---- Device prompts ---- */

#define FC_PROMPT_HISTORY 8

typedef struct {
    bool shown;
    FcLinkPrompt cur;
    uint32_t since_ms;
    struct {
        uint32_t id;
        uint8_t answer;   ///< FcLinkAnswer
    } done[FC_PROMPT_HISTORY];
    int done_next;
} FcPromptState;

void fc_prompt_init(FcPromptState* s);
/// ESP_ERR_INVALID_ARG for a NULL prompt, id 0 or an unknown kind;
/// ESP_ERR_INVALID_STATE when !can_show or a prompt is shown already. The stored
/// copy has its strings terminated and non-printable bytes replaced.
esp_err_t fc_prompt_show(FcPromptState* s, const FcLinkPrompt* p, bool can_show, uint32_t now_ms);
/// Pending while `id` is shown; its recorded answer after it closed; Gone for an
/// id never seen (or forgotten).
FcLinkAnswer fc_prompt_answer(const FcPromptState* s, uint32_t id);
/// Close `id` if it is the one shown, recording `answer` (Pending counts as
/// Gone; Accept on a pairing prompt counts as Cancel). True if it was shown.
bool fc_prompt_close(FcPromptState* s, uint32_t id, FcLinkAnswer answer);
/// Close whatever is shown as Gone (app started, lock). True if one was shown.
bool fc_prompt_close_any(FcPromptState* s);
/// Close the prompt shown longer than `max_ms` as Gone. True if it did.
bool fc_prompt_expire(FcPromptState* s, uint32_t now_ms, uint32_t max_ms);
bool fc_prompt_current(const FcPromptState* s, FcLinkPrompt* out);

/* ---- Remote input queue ---- */

// 16 taps or 32 key presses. fc_input waits for room instead of dropping
// (fc_input_inject_*), and hands an item to the front only when the front's
// queue can take it whole (fc_inject_next_need), so a burst is delayed, not lost.
#define FC_INJECT_QUEUE 32

typedef struct {
    FcInputOut q[FC_INJECT_QUEUE];
    int head;
    int count;
} FcInjectQueue;

void fc_inject_init(FcInjectQueue* q);
/// Queue a key press (FcLinkKey 1..3). ESP_ERR_INVALID_ARG for a bad key,
/// ESP_ERR_NO_MEM when the queue is full.
esp_err_t fc_inject_key(FcInjectQueue* q, int link_key, bool long_press);
/// Queue a tap: a touch down and up at (x, y). ESP_ERR_INVALID_ARG off-screen,
/// ESP_ERR_NO_MEM when there is no room for both.
esp_err_t fc_inject_tap(FcInjectQueue* q, int x, int y);
bool fc_inject_pop(FcInjectQueue* q, FcInputOut* out);
/// Front-queue slots the next pop needs: 0 when empty, 2 for a tap (its down and
/// up go together), else 1.
int fc_inject_next_need(const FcInjectQueue* q);
/// Free slots.
int fc_inject_room(const FcInjectQueue* q);

/* ---- OTA ---- */

#define FC_OTA_MIN_BATTERY_PCT 30
#define FC_OTA_PROJECT_NAME "fangcunos"

typedef struct {
    bool locked;
    bool busy;             ///< an app runs, or a session is open
    bool has_slot;         ///< a next update partition exists (table migrated)
    uint32_t slot_bytes;   ///< its size
    uint32_t size;         ///< announced image size
    bool battery_valid;
    uint8_t battery_pct;
    bool on_power;         ///< charging or full
} FcOtaCheckIn;

/// The order of protocol §3.8: locked, busy, no partition, too large (also 0
/// bytes or bigger than the slot), battery (< 30 % and not on power).
FcOtaResult fc_ota_precheck(const FcOtaCheckIn* in);
/// Progress in tenths, 0..10 (10 only when everything is written).
int fc_ota_tenths(uint32_t written, uint32_t total);
/// esp_app_desc_t.project_name (32 bytes, maybe not terminated) is "fangcunos".
bool fc_ota_project_ok(const char* name, size_t field_size);

/* Crash-loop counter (design §4.3 step 5), kept in RTC_NOINIT by fc_ota.c. */

#define FC_OTA_GUARD_LIMIT 3

typedef enum {
    FcResetOther = 0,     ///< software reset, deep sleep, USB ...: counter kept
    FcResetPowerOn,       ///< power-on: RTC memory is garbage, counter starts at 0
    FcResetCrash,         ///< panic, interrupt / task / other watchdog, brownout: +1
} FcResetKind;

/// The counter for this boot. `stored_valid`: the RTC record passed its check.
uint32_t fc_ota_guard_count(bool stored_valid, uint32_t stored, FcResetKind reset);
/// Roll back to factory: running from an OTA slot and the counter reached the limit.
bool fc_ota_guard_rollback(uint32_t count, bool on_ota_slot);

/* ---- Lock and sleep (M4, rule of 2026-12-20) ----
 * A lock only shows the lock page, refuses remote input and needs the power key
 * to end; Wi-Fi and FCLink keep running. FcSettingSleepAfterSec after the
 * lock the device sleeps (FcSettingSleepTier); only the sleep turns Wi-Fi off.
 * PC connection mode (FcPowerHoldLink held): no idle lock, no sleep (so no auto
 * power-off either); the power key still locks. An update (FcPowerHoldOta): no
 * lock, no sleep, the key does nothing. A FCLink prompt on screen: no idle
 * lock. Each of them restarts the clocks it stops, so they count from zero once
 * it ends. */

typedef enum {
    FcPowerActNone = 0,
    FcPowerActLockKey,    ///< power key while unlocked
    FcPowerActLockIdle,   ///< idle timer ran out
    FcPowerActUnlock,     ///< power key while locked and awake
    FcPowerActSleep,      ///< locked for FcSettingSleepAfterSec
} FcPowerAct;

typedef struct {
    uint32_t idle_since_ms;    ///< last touch / key / remote input, or the end of a hold
    uint32_t locked_since_ms;  ///< the lock, a pickup wake, or the end of PC mode while locked
} FcPowerClock;

typedef struct {
    uint32_t now_ms;
    uint32_t lock_timeout_ms;  ///< idle auto-lock after this long; 0 = never
    uint32_t sleep_after_ms;   ///< sleep this long after the lock; 0 = at once
    bool locked;
    bool key_pressed;          ///< power key short press this pass
    bool finger_down;          ///< a touch gesture is in progress: no lock now
    bool pc_mode;              ///< FcPowerHoldLink held
    bool ota_held;             ///< FcPowerHoldOta held
    bool prompt_shown;         ///< a FCLink prompt is on screen
} FcPowerIn;

/// Both clocks start at `now_ms` (boot, after a lock, unlock or wake).
void fc_power_clock_reset(FcPowerClock* c, uint32_t now_ms);
/// One pass of the input thread: what to do now. Updates the clocks for the
/// holds; the caller restarts them after acting (fc_power_clock_reset).
FcPowerAct fc_power_decide(const FcPowerIn* in, FcPowerClock* c);

#ifdef __cplusplus
}
#endif
