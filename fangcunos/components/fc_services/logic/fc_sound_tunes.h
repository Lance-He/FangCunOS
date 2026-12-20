/*
 * Pure parts of the sound service (M3 spec §6): note names -> Hz, scores written
 * as "note name / note length" -> FcNote lists, the tune and cue tables, limits
 * of the app API, and the priority rule. No ESP-IDF; host-tested in
 * test_host/fc_sound_test.c. fc_sound.c plays the results.
 *
 * Score syntax: tokens separated by spaces.
 *     <name><octave>/<length>[.][~]   e.g. "A4/4", "D#5/16", "Bb3/2.", "C7/32~"
 *     R/<length>[.]                   a rest
 * A trailing '~' slurs the note into the next one: no gap after it (used for the
 * fast arpeggio that makes one buzzer sound like a chord).
 * length is the note value: 1 whole, 2 half, 4 quarter, 8 eighth, 16 sixteenth,
 * 32; a trailing '.' makes it dotted (x 1.5). Tempo is quarter notes per minute.
 * Each sounding note is followed by a short silence (FC_SOUND_GAP_MS, taken from
 * its own length) so repeated pitches are heard as separate notes.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fc_api.h"
#include "fc_services.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FC_SOUND_MAX_NOTES 256     ///< per melody (fc_app_play, tunes, cues)
#define FC_SOUND_CUE_MAX 128       ///< buffer for one system cue / tune (fades and clicks are many short notes)
#define FC_SOUND_MAX_TUNE_MS 3000  ///< every boot / shutdown tune
#define FC_SOUND_GAP_MS 20         ///< silence after each note of a score

/* App API limits (fc_api.h): tones 70..6000 Hz, notes 10..2000 ms. */
#define FC_SOUND_APP_HZ_MIN 70
#define FC_SOUND_APP_HZ_MAX 6000
#define FC_SOUND_APP_MS_MIN 10
#define FC_SOUND_APP_MS_MAX 2000
/* What fc_hal_buzzer_tone() accepts (the driver itself clamps to 70..6000). */
#define FC_SOUND_HAL_HZ_MIN 100
#define FC_SOUND_HAL_HZ_MAX 6000

/// Frequency of a note name ("A4" = 440, "C#5", "Eb3"), rounded to whole Hz.
/// 0 for "R" (rest), -1 for anything else (bad letter, accidental or octave 0..8).
int fc_sound_note_hz(const char* name);

/// Parse a score at `bpm` quarter notes per minute into at most `max` notes.
/// Returns the number of notes, or -1 on a bad token, bpm out of 30..400, or too
/// many notes.
int fc_sound_parse(const char* score, int bpm, FcNote* out, int max);

/// Total length in ms.
uint32_t fc_sound_total_ms(const FcNote* notes, int count);

/// The score and tempo of a tune (boot or shutdown variant). NULL for FcTuneNone,
/// an unknown tune, and FcTuneOriginal (built in code: it uses a fade, see .c).
const char* fc_sound_tune_score(FcTune tune, bool shutdown, int* bpm);
/// The tune as notes; 0 for FcTuneNone / unknown, -1 if the table is broken.
int fc_sound_tune_notes(FcTune tune, bool shutdown, FcNote* out, int max);
/// Notes of a short cue (Key, Lock, Unlock, Notice, Error, BatteryLow); 0 for
/// Boot / Shutdown (those are tunes, chosen by the settings) and unknown cues.
int fc_sound_cue_notes(FcSoundCue cue, FcNote* out, int max);

/* ---- App API checks ---- */

/// fc_app_beep(): true if 70..6000 Hz and 10..2000 ms.
bool fc_sound_beep_ok(uint32_t freq_hz, uint32_t ms);
/// fc_app_play(): 1..256 notes, each a rest (0 Hz) or 70..6000 Hz, 10..2000 ms.
bool fc_sound_notes_ok(const FcNote* notes, int count);
/// Frequency handed to fc_hal_buzzer_tone(): 70..99 Hz are raised to 100 Hz.
uint32_t fc_sound_hal_hz(uint32_t freq_hz);

/* ---- Priority ---- */

typedef enum {
    FcSoundClassNone = 0,   ///< nothing playing
    FcSoundClassKey,        ///< key click
    FcSoundClassCue,        ///< lock, unlock, notice, error, battery low
    FcSoundClassApp,        ///< the running app's beep / melody
    FcSoundClassTune,       ///< boot / shutdown tune, settings preview
} FcSoundClass;

/// Class of a system cue.
FcSoundClass fc_sound_cue_class(FcSoundCue cue);

/// Whether `incoming` replaces what is playing (`playing`); false drops it.
///   - a key click never interrupts anything but another key click;
///   - an app sound does not interrupt a boot / shutdown tune;
///   - every other cue, and tunes, replace whatever is playing.
bool fc_sound_accepts(FcSoundClass playing, FcSoundClass incoming);

#ifdef __cplusplus
}
#endif
