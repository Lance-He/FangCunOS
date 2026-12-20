/*
 * Sound service (M3 spec §6; contract: pos_services.h "M3.4", pos_api.h "Sound").
 *
 * One sound thread plays note lists through pos_hal_buzzer_tone() (one square-wave
 * tone at a time, the driver's LEDC path). The multi-voice score player of the
 * vendor driver is never used: it runs a 32 kHz interrupt that disturbs the panel.
 *
 * Requests go into a one-slot queue: a newer accepted request replaces an older
 * one that has not started, and aborts the one playing (pos_sound_accepts() in
 * logic/pos_sound_tunes.c decides what may replace what). Long notes are played
 * in chunks of CHUNK_MS so a replacement or a stop is heard within that time.
 * Melodies are copied into static system memory (never the app heap).
 *
 * The thread starts on first use. Nothing plays while PosSettingSound is 0; the
 * setting is also checked between chunks, so turning sound off stops a melody.
 */
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pos_hal_buzzer.h"
#include "pos_mutex.h"
#include "pos_sound_sys.h"
#include "pos_sound_tunes.h"
#include "pos_svc_internal.h"
#include "pos_thread.h"

static const char* TAG = POS_SVC_TAG;

// Each note is one tone call up to this long (2026-12-16: 100 ms chunks restarted
// the PWM inside every longer note and made it crackle). Tune notes are <= 600 ms;
// a stop or replacement is heard at the end of the current note.
#define CHUNK_MS 600u
#define WAIT_POLL_MS 10u

enum { InitNone = 0, InitBusy = 1, InitReady = 2, InitFailed = 3 };

static int s_init;
static PosMutex* s_lock;
static PosSemaphore* s_wake;
static PosThread* s_thread;

/* Guarded by s_lock (s_gen is also read without it, atomically). */
static PosNote s_pending[POS_SOUND_MAX_NOTES];
static int s_pending_count;
static PosSoundClass s_pending_class;
static bool s_has_pending;
static PosSoundClass s_playing = PosSoundClassNone;
static uint32_t s_playing_gen;
static uint32_t s_gen;       ///< bumped by every accepted request and every stop
static uint32_t s_done_gen;  ///< generation of the last request that finished playing

/* Only the sound thread touches this. */
static PosNote s_play[POS_SOUND_MAX_NOTES];

static bool sound_on(void) {
    return pos_setting_get(PosSettingSound) != 0;
}

static void lock(void) {
    (void)pos_mutex_acquire(s_lock, 0xFFFFFFFFu);
}

static void unlock(void) {
    (void)pos_mutex_release(s_lock);
}

static uint32_t gen_now(void) {
    return __atomic_load_n(&s_gen, __ATOMIC_ACQUIRE);
}

static void gen_bump_locked(void) {
    __atomic_store_n(&s_gen, s_gen + 1, __ATOMIC_RELEASE);
}

static PosSoundClass active_locked(void) {
    return s_has_pending ? s_pending_class : s_playing;
}

static bool aborted(uint32_t gen) {
    return gen_now() != gen || !sound_on();
}

static void play_list(int count, uint32_t gen) {
    for (int i = 0; i < count && !aborted(gen); i++) {
        uint32_t left = s_play[i].ms;
        while (left > 0 && !aborted(gen)) {
            const uint32_t chunk = left < CHUNK_MS ? left : CHUNK_MS;
            esp_err_t err = ESP_FAIL;
            if (s_play[i].freq_hz != 0) err = pos_hal_buzzer_tone(pos_sound_hal_hz(s_play[i].freq_hz), chunk);
            // A rest, or a tone the driver refused: keep the timing.
            if (err != ESP_OK) vTaskDelay(pdMS_TO_TICKS(chunk) > 0 ? pdMS_TO_TICKS(chunk) : 1);
            left -= chunk;
        }
    }
}

static int32_t sound_thread(void* ctx) {
    (void)ctx;
    for (;;) {
        (void)pos_semaphore_acquire(s_wake, 0xFFFFFFFFu);
        lock();
        if (!s_has_pending) {
            unlock();
            continue;
        }
        const int count = s_pending_count;
        memcpy(s_play, s_pending, (size_t)count * sizeof(PosNote));
        const uint32_t gen = s_gen;
        s_has_pending = false;
        s_playing = s_pending_class;
        s_playing_gen = gen;
        unlock();

        play_list(count, gen);

        lock();
        if (s_playing_gen == gen) s_playing = PosSoundClassNone;
        s_done_gen = gen;
        unlock();
    }
    return 0;
}

static bool ensure_started(void) {
    int expected = InitNone;
    if (__atomic_compare_exchange_n(&s_init, &expected, InitBusy, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        s_lock = pos_mutex_alloc();
        s_wake = pos_semaphore_alloc(1, 0);
        if (s_lock != NULL && s_wake != NULL) {
            const PosThreadConfig cfg = {
                .name = "sound",
                .stack_size = 3072,
                .priority = PosPriorityHigh,
                .core = POS_CORE_ANY,
                .app_id = POS_APP_NONE,
            };
            s_thread = pos_thread_start(&cfg, sound_thread, NULL);
        }
        const bool ok = s_lock != NULL && s_wake != NULL && s_thread != NULL;
        if (!ok) ESP_LOGE(TAG, "sound: cannot start the sound thread");
        __atomic_store_n(&s_init, ok ? InitReady : InitFailed, __ATOMIC_RELEASE);
        return ok;
    }
    while (__atomic_load_n(&s_init, __ATOMIC_ACQUIRE) == InitBusy) vTaskDelay(1);
    return __atomic_load_n(&s_init, __ATOMIC_ACQUIRE) == InitReady;
}

/// Queue a melody. Returns its generation, 0 if it was not queued.
static uint32_t submit(const PosNote* notes, int count, PosSoundClass cls) {
    if (count <= 0 || count > POS_SOUND_MAX_NOTES || !sound_on() || !ensure_started()) return 0;
    lock();
    if (!pos_sound_accepts(active_locked(), cls)) {
        unlock();
        return 0;
    }
    memcpy(s_pending, notes, (size_t)count * sizeof(PosNote));
    s_pending_count = count;
    s_pending_class = cls;
    s_has_pending = true;
    gen_bump_locked();
    const uint32_t gen = s_gen;
    unlock();
    (void)pos_semaphore_release(s_wake);  // already signalled is fine
    return gen;
}

/// Notes of a cue (Boot / Shutdown through the tune settings). 0: nothing to play.
static int cue_notes(PosSoundCue cue, PosNote* out) {
    switch (cue) {
        case PosSoundKey:
            if (pos_setting_get(PosSettingKeyClick) == 0) return 0;
            return pos_sound_cue_notes(cue, out, POS_SOUND_CUE_MAX);
        case PosSoundBoot:
            return pos_sound_tune_notes((PosTune)pos_setting_get(PosSettingBootTune), false, out, POS_SOUND_CUE_MAX);
        case PosSoundShutdown:
            return pos_sound_tune_notes((PosTune)pos_setting_get(PosSettingShutdownTune), true, out,
                                        POS_SOUND_CUE_MAX);
        default:
            return pos_sound_cue_notes(cue, out, POS_SOUND_CUE_MAX);
    }
}

static uint32_t cue_submit(PosSoundCue cue) {
    if ((int)cue < 0 || cue >= PosSoundCueCount || !sound_on()) return 0;
    PosNote notes[POS_SOUND_CUE_MAX];  // fits every cue and tune (checked by the host tests)
    const int n = cue_notes(cue, notes);
    if (n <= 0 || n > POS_SOUND_CUE_MAX) return 0;
    return submit(notes, n, pos_sound_cue_class(cue));
}

/* ---- pos_services.h ---- */

void pos_sound_cue(PosSoundCue cue) {
    (void)cue_submit(cue);
}

void pos_sound_cue_wait(PosSoundCue cue, uint32_t timeout_ms) {
    const uint32_t gen = cue_submit(cue);
    if (gen == 0) return;
    const uint32_t start = pos_svc_millis();
    for (;;) {
        lock();
        const bool done = s_done_gen == gen;
        unlock();
        // Finished, replaced by something newer, or sound turned off: stop waiting.
        if (done || gen_now() != gen || !sound_on()) return;
        if (pos_svc_millis() - start >= timeout_ms) return;
        vTaskDelay(pdMS_TO_TICKS(WAIT_POLL_MS));
    }
}

void pos_sound_preview(PosTune tune, bool shutdown_variant) {
    if (tune == PosTuneNone) {
        pos_sound_stop();
        return;
    }
    PosNote notes[POS_SOUND_CUE_MAX];
    const int n = pos_sound_tune_notes(tune, shutdown_variant, notes, POS_SOUND_CUE_MAX);
    if (n > 0) (void)submit(notes, n, PosSoundClassTune);
}

void pos_sound_stop(void) {
    if (__atomic_load_n(&s_init, __ATOMIC_ACQUIRE) != InitReady) return;
    lock();
    s_has_pending = false;
    s_playing = PosSoundClassNone;
    gen_bump_locked();
    unlock();
    // The current chunk (at most CHUNK_MS) ends with the pin low (driver).
}

bool pos_sound_busy(void) {
    if (__atomic_load_n(&s_init, __ATOMIC_ACQUIRE) != InitReady) return false;
    lock();
    const bool busy = active_locked() != PosSoundClassNone;
    unlock();
    return busy;
}

/* ---- pos_sound_sys.h (apps) ---- */

int pos_sound_app_beep(uint32_t freq_hz, uint32_t ms) {
    if (!pos_sound_beep_ok(freq_hz, ms)) return -1;
    const PosNote note = {(uint16_t)freq_hz, (uint16_t)ms};
    (void)submit(&note, 1, PosSoundClassApp);
    return 0;
}

int pos_sound_app_play(const PosNote* notes, int count) {
    if (!pos_sound_notes_ok(notes, count)) return -1;
    (void)submit(notes, count, PosSoundClassApp);
    return 0;
}

void pos_sound_app_stop(void) {
    if (__atomic_load_n(&s_init, __ATOMIC_ACQUIRE) != InitReady) return;
    lock();
    if (s_has_pending && s_pending_class == PosSoundClassApp) s_has_pending = false;
    if (s_playing == PosSoundClassApp) {
        s_playing = PosSoundClassNone;
        gen_bump_locked();
    }
    unlock();
}
