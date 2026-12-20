/*
 * Pure parts of the PicoLink system side (M4, docs/03_design/M4_PicoLink_设计.md
 * §4.2/§4.3, contract include_sys/pos_link_sys.h). No ESP-IDF, no FreeRTOS:
 * host-tested by test_host/pos_link_logic_test.c. The locks are the callers'.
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

#include "pos_input_logic.h"
#include "pos_link_sys.h"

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
void pos_logline_parse(char* buf, PosLogLine* out);

/* ---- Log ring ---- */

typedef struct {
    PosLogLine* lines;   ///< `cap` slots, owned by the caller
    uint32_t cap;
    uint32_t next_seq;   ///< seq of the next line; the newest stored line is next_seq - 1
} PosLogRing;

void pos_logring_reset(PosLogRing* r, PosLogLine* storage, uint32_t cap);
/// Store a line (its seq is assigned here, 1, 2, 3 ...), overwriting the oldest.
uint32_t pos_logring_push(PosLogRing* r, const PosLogLine* line);
/// Seq of the newest line, 0 when empty.
uint32_t pos_logring_newest(const PosLogRing* r);
/// Copy up to `max` lines with seq > after, oldest first. `dropped` (may be NULL)
/// gets how many of the lines after `after` were overwritten already.
int pos_logring_copy(const PosLogRing* r, uint32_t after, PosLogLine* out, int max, uint32_t* dropped);

/* ---- Device prompts ---- */

#define POS_PROMPT_HISTORY 8

typedef struct {
    bool shown;
    PosLinkPrompt cur;
    uint32_t since_ms;
    struct {
        uint32_t id;
        uint8_t answer;   ///< PosLinkAnswer
    } done[POS_PROMPT_HISTORY];
    int done_next;
} PosPromptState;

void pos_prompt_init(PosPromptState* s);
/// ESP_ERR_INVALID_ARG for a NULL prompt, id 0 or an unknown kind;
/// ESP_ERR_INVALID_STATE when !can_show or a prompt is shown already. The stored
/// copy has its strings terminated and non-printable bytes replaced.
esp_err_t pos_prompt_show(PosPromptState* s, const PosLinkPrompt* p, bool can_show, uint32_t now_ms);
/// Pending while `id` is shown; its recorded answer after it closed; Gone for an
/// id never seen (or forgotten).
PosLinkAnswer pos_prompt_answer(const PosPromptState* s, uint32_t id);
/// Close `id` if it is the one shown, recording `answer` (Pending counts as
/// Gone; Accept on a pairing prompt counts as Cancel). True if it was shown.
bool pos_prompt_close(PosPromptState* s, uint32_t id, PosLinkAnswer answer);
/// Close whatever is shown as Gone (app started, lock). True if one was shown.
bool pos_prompt_close_any(PosPromptState* s);
/// Close the prompt shown longer than `max_ms` as Gone. True if it did.
bool pos_prompt_expire(PosPromptState* s, uint32_t now_ms, uint32_t max_ms);
bool pos_prompt_current(const PosPromptState* s, PosLinkPrompt* out);

/* ---- Remote input queue ---- */

// 16 taps or 32 key presses. pos_input waits for room instead of dropping
// (pos_input_inject_*), and hands an item to the front only when the front's
// queue can take it whole (pos_inject_next_need), so a burst is delayed, not lost.
#define POS_INJECT_QUEUE 32

typedef struct {
    PosInputOut q[POS_INJECT_QUEUE];
    int head;
    int count;
} PosInjectQueue;

void pos_inject_init(PosInjectQueue* q);
/// Queue a key press (PosLinkKey 1..3). ESP_ERR_INVALID_ARG for a bad key,
/// ESP_ERR_NO_MEM when the queue is full.
esp_err_t pos_inject_key(PosInjectQueue* q, int link_key, bool long_press);
/// Queue a tap: a touch down and up at (x, y). ESP_ERR_INVALID_ARG off-screen,
/// ESP_ERR_NO_MEM when there is no room for both.
esp_err_t pos_inject_tap(PosInjectQueue* q, int x, int y);
bool pos_inject_pop(PosInjectQueue* q, PosInputOut* out);
/// Front-queue slots the next pop needs: 0 when empty, 2 for a tap (its down and
/// up go together), else 1.
int pos_inject_next_need(const PosInjectQueue* q);
/// Free slots.
int pos_inject_room(const PosInjectQueue* q);

/* ---- OTA ---- */

#define POS_OTA_MIN_BATTERY_PCT 30
#define POS_OTA_PROJECT_NAME "picoos"

typedef struct {
    bool locked;
    bool busy;             ///< an app runs, or a session is open
    bool has_slot;         ///< a next update partition exists (table migrated)
    uint32_t slot_bytes;   ///< its size
    uint32_t size;         ///< announced image size
    bool battery_valid;
    uint8_t battery_pct;
    bool on_power;         ///< charging or full
} PosOtaCheckIn;

/// The order of protocol §3.8: locked, busy, no partition, too large (also 0
/// bytes or bigger than the slot), battery (< 30 % and not on power).
PosOtaResult pos_ota_precheck(const PosOtaCheckIn* in);
/// Progress in tenths, 0..10 (10 only when everything is written).
int pos_ota_tenths(uint32_t written, uint32_t total);
/// esp_app_desc_t.project_name (32 bytes, maybe not terminated) is "picoos".
bool pos_ota_project_ok(const char* name, size_t field_size);

/* Crash-loop counter (design §4.3 step 5), kept in RTC_NOINIT by pos_ota.c. */

#define POS_OTA_GUARD_LIMIT 3

typedef enum {
    PosResetOther = 0,     ///< software reset, deep sleep, USB ...: counter kept
    PosResetPowerOn,       ///< power-on: RTC memory is garbage, counter starts at 0
    PosResetCrash,         ///< panic, interrupt / task / other watchdog, brownout: +1
} PosResetKind;

/// The counter for this boot. `stored_valid`: the RTC record passed its check.
uint32_t pos_ota_guard_count(bool stored_valid, uint32_t stored, PosResetKind reset);
/// Roll back to factory: running from an OTA slot and the counter reached the limit.
bool pos_ota_guard_rollback(uint32_t count, bool on_ota_slot);

/* ---- Lock and sleep (M4, rule of 2026-12-20) ----
 * A lock only shows the lock page, refuses remote input and needs the power key
 * to end; Wi-Fi and PicoLink keep running. PosSettingSleepAfterSec after the
 * lock the device sleeps (PosSettingSleepTier); only the sleep turns Wi-Fi off.
 * PC connection mode (PosPowerHoldLink held): no idle lock, no sleep (so no auto
 * power-off either); the power key still locks. An update (PosPowerHoldOta): no
 * lock, no sleep, the key does nothing. A PicoLink prompt on screen: no idle
 * lock. Each of them restarts the clocks it stops, so they count from zero once
 * it ends. */

typedef enum {
    PosPowerActNone = 0,
    PosPowerActLockKey,    ///< power key while unlocked
    PosPowerActLockIdle,   ///< idle timer ran out
    PosPowerActUnlock,     ///< power key while locked and awake
    PosPowerActSleep,      ///< locked for PosSettingSleepAfterSec
} PosPowerAct;

typedef struct {
    uint32_t idle_since_ms;    ///< last touch / key / remote input, or the end of a hold
    uint32_t locked_since_ms;  ///< the lock, a pickup wake, or the end of PC mode while locked
} PosPowerClock;

typedef struct {
    uint32_t now_ms;
    uint32_t lock_timeout_ms;  ///< idle auto-lock after this long; 0 = never
    uint32_t sleep_after_ms;   ///< sleep this long after the lock; 0 = at once
    bool locked;
    bool key_pressed;          ///< power key short press this pass
    bool finger_down;          ///< a touch gesture is in progress: no lock now
    bool pc_mode;              ///< PosPowerHoldLink held
    bool ota_held;             ///< PosPowerHoldOta held
    bool prompt_shown;         ///< a PicoLink prompt is on screen
} PosPowerIn;

/// Both clocks start at `now_ms` (boot, after a lock, unlock or wake).
void pos_power_clock_reset(PosPowerClock* c, uint32_t now_ms);
/// One pass of the input thread: what to do now. Updates the clocks for the
/// holds; the caller restarts them after acting (pos_power_clock_reset).
PosPowerAct pos_power_decide(const PosPowerIn* in, PosPowerClock* c);

#ifdef __cplusplus
}
#endif
