/*
 * Sound service (M3 spec §6; contract: fc_services.h "M3.4", fc_api.h "Sound").
 *
 * One sound thread plays note lists through fc_hal_buzzer_tone() (one square-wave
 * tone at a time, the driver's LEDC path). The multi-voice score player of the
 * vendor driver is never used: it runs a 32 kHz interrupt that disturbs the panel.
 *
 * Requests go into a one-slot queue: a newer accepted request replaces an older
 * one that has not started, and aborts the one playing (fc_sound_accepts() in
 * logic/fc_sound_tunes.c decides what may replace what). Long notes are played
 * in chunks of CHUNK_MS so a replacement or a stop is heard within that time.
 * Melodies are copied into static system memory (never the app heap).
 *
 * The thread starts on first use. Nothing plays while FcSettingSound is 0; the
 * setting is also checked between chunks, so turning sound off stops a melody.
 */
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fc_hal_buzzer.h"
#include "fc_mutex.h"
#include "fc_sound_sys.h"
#include "fc_sound_tunes.h"
#include "fc_svc_internal.h"
#include "fc_thread.h"

static const char* TAG = FC_SVC_TAG;

// Each note is one tone call up to this long (2026-12-16: 100 ms chunks restarted
// the PWM inside every longer note and made it crackle). Tune notes are <= 600 ms;
// a stop or replacement is heard at the end of the current note.
#define CHUNK_MS 600u
#define WAIT_POLL_MS 10u

enum { InitNone = 0, InitBusy = 1, InitReady = 2, InitFailed = 3 };

static int s_init;
static FcMutex* s_lock;
static FcSemaphore* s_wake;
static FcThread* s_thread;

/* Guarded by s_lock (s_gen is also read without it, atomically). */
static FcNote s_pending[FC_SOUND_MAX_NOTES];
static int s_pending_count;
static FcSoundClass s_pending_class;
static bool s_has_pending;
static FcSoundClass s_playing = FcSoundClassNone;
static uint32_t s_playing_gen;
static uint32_t s_gen;       ///< bumped by every accepted request and every stop
static uint32_t s_done_gen;  ///< generation of the last request that finished playing

/* Only the sound thread touches this. */
static FcNote s_play[FC_SOUND_MAX_NOTES];

static bool sound_on(void) {
    return fc_setting_get(FcSettingSound) != 0;
}

static void lock(void) {
    (void)fc_mutex_acquire(s_lock, 0xFFFFFFFFu);
}

static void unlock(void) {
    (void)fc_mutex_release(s_lock);
}

static uint32_t gen_now(void) {
    return __atomic_load_n(&s_gen, __ATOMIC_ACQUIRE);
}

static void gen_bump_locked(void) {
    __atomic_store_n(&s_gen, s_gen + 1, __ATOMIC_RELEASE);
}

static FcSoundClass active_locked(void) {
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
            if (s_play[i].freq_hz != 0) err = fc_hal_buzzer_tone(fc_sound_hal_hz(s_play[i].freq_hz), chunk);
            // A rest, or a tone the driver refused: keep the timing.
            if (err != ESP_OK) vTaskDelay(pdMS_TO_TICKS(chunk) > 0 ? pdMS_TO_TICKS(chunk) : 1);
            left -= chunk;
        }
    }
}

static int32_t sound_thread(void* ctx) {
    (void)ctx;
    for (;;) {
        (void)fc_semaphore_acquire(s_wake, 0xFFFFFFFFu);
        lock();
        if (!s_has_pending) {
            unlock();
            continue;
        }
        const int count = s_pending_count;
        memcpy(s_play, s_pending, (size_t)count * sizeof(FcNote));
        const uint32_t gen = s_gen;
        s_has_pending = false;
        s_playing = s_pending_class;
        s_playing_gen = gen;
        unlock();

        play_list(count, gen);

        lock();
        if (s_playing_gen == gen) s_playing = FcSoundClassNone;
        s_done_gen = gen;
        unlock();
    }
    return 0;
}

static bool ensure_started(void) {
    int expected = InitNone;
    if (__atomic_compare_exchange_n(&s_init, &expected, InitBusy, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        s_lock = fc_mutex_alloc();
        s_wake = fc_semaphore_alloc(1, 0);
        if (s_lock != NULL && s_wake != NULL) {
            const FcThreadConfig cfg = {
                .name = "sound",
                .stack_size = 3072,
                .priority = FcPriorityHigh,
                .core = FC_CORE_ANY,
                .app_id = FC_APP_NONE,
            };
            s_thread = fc_thread_start(&cfg, sound_thread, NULL);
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
static uint32_t submit(const FcNote* notes, int count, FcSoundClass cls) {
    if (count <= 0 || count > FC_SOUND_MAX_NOTES || !sound_on() || !ensure_started()) return 0;
    lock();
    if (!fc_sound_accepts(active_locked(), cls)) {
        unlock();
        return 0;
    }
    memcpy(s_pending, notes, (size_t)count * sizeof(FcNote));
    s_pending_count = count;
    s_pending_class = cls;
    s_has_pending = true;
    gen_bump_locked();
    const uint32_t gen = s_gen;
    unlock();
    (void)fc_semaphore_release(s_wake);  // already signalled is fine
    return gen;
}

/// Notes of a cue (Boot / Shutdown through the tune settings). 0: nothing to play.
static int cue_notes(FcSoundCue cue, FcNote* out) {
    switch (cue) {
        case FcSoundKey:
            if (fc_setting_get(FcSettingKeyClick) == 0) return 0;
            return fc_sound_cue_notes(cue, out, FC_SOUND_CUE_MAX);
        case FcSoundBoot:
            return fc_sound_tune_notes((FcTune)fc_setting_get(FcSettingBootTune), false, out, FC_SOUND_CUE_MAX);
        case FcSoundShutdown:
            return fc_sound_tune_notes((FcTune)fc_setting_get(FcSettingShutdownTune), true, out,
                                        FC_SOUND_CUE_MAX);
        default:
            return fc_sound_cue_notes(cue, out, FC_SOUND_CUE_MAX);
    }
}

static uint32_t cue_submit(FcSoundCue cue) {
    if ((int)cue < 0 || cue >= FcSoundCueCount || !sound_on()) return 0;
    FcNote notes[FC_SOUND_CUE_MAX];  // fits every cue and tune (checked by the host tests)
    const int n = cue_notes(cue, notes);
    if (n <= 0 || n > FC_SOUND_CUE_MAX) return 0;
    return submit(notes, n, fc_sound_cue_class(cue));
}

/* ---- fc_services.h ---- */

void fc_sound_cue(FcSoundCue cue) {
    (void)cue_submit(cue);
}

void fc_sound_cue_wait(FcSoundCue cue, uint32_t timeout_ms) {
    const uint32_t gen = cue_submit(cue);
    if (gen == 0) return;
    const uint32_t start = fc_svc_millis();
    for (;;) {
        lock();
        const bool done = s_done_gen == gen;
        unlock();
        // Finished, replaced by something newer, or sound turned off: stop waiting.
        if (done || gen_now() != gen || !sound_on()) return;
        if (fc_svc_millis() - start >= timeout_ms) return;
        vTaskDelay(pdMS_TO_TICKS(WAIT_POLL_MS));
    }
}

void fc_sound_preview(FcTune tune, bool shutdown_variant) {
    if (tune == FcTuneNone) {
        fc_sound_stop();
        return;
    }
    FcNote notes[FC_SOUND_CUE_MAX];
    const int n = fc_sound_tune_notes(tune, shutdown_variant, notes, FC_SOUND_CUE_MAX);
    if (n > 0) (void)submit(notes, n, FcSoundClassTune);
}

void fc_sound_stop(void) {
    if (__atomic_load_n(&s_init, __ATOMIC_ACQUIRE) != InitReady) return;
    lock();
    s_has_pending = false;
    s_playing = FcSoundClassNone;
    gen_bump_locked();
    unlock();
    // The current chunk (at most CHUNK_MS) ends with the pin low (driver).
}

bool fc_sound_busy(void) {
    if (__atomic_load_n(&s_init, __ATOMIC_ACQUIRE) != InitReady) return false;
    lock();
    const bool busy = active_locked() != FcSoundClassNone;
    unlock();
    return busy;
}

/* ---- fc_sound_sys.h (apps) ---- */

int fc_sound_app_beep(uint32_t freq_hz, uint32_t ms) {
    if (!fc_sound_beep_ok(freq_hz, ms)) return -1;
    const FcNote note = {(uint16_t)freq_hz, (uint16_t)ms};
    (void)submit(&note, 1, FcSoundClassApp);
    return 0;
}

int fc_sound_app_play(const FcNote* notes, int count) {
    if (!fc_sound_notes_ok(notes, count)) return -1;
    (void)submit(notes, count, FcSoundClassApp);
    return 0;
}

void fc_sound_app_stop(void) {
    if (__atomic_load_n(&s_init, __ATOMIC_ACQUIRE) != InitReady) return;
    lock();
    if (s_has_pending && s_pending_class == FcSoundClassApp) s_has_pending = false;
    if (s_playing == FcSoundClassApp) {
        s_playing = FcSoundClassNone;
        gen_bump_locked();
    }
    unlock();
}
