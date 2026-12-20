/*
 * Pure parts of the sound service (M3 spec §6): note names -> Hz, scores written
 * as "note name / note length" -> PosNote lists, the tune and cue tables, limits
 * of the app API, and the priority rule. No ESP-IDF; host-tested in
 * test_host/pos_sound_test.c. pos_sound.c plays the results.
 *
 * Score syntax: tokens separated by spaces.
 *     <name><octave>/<length>[.][~]   e.g. "A4/4", "D#5/16", "Bb3/2.", "C7/32~"
 *     R/<length>[.]                   a rest
 * A trailing '~' slurs the note into the next one: no gap after it (used for the
 * fast arpeggio that makes one buzzer sound like a chord).
 * length is the note value: 1 whole, 2 half, 4 quarter, 8 eighth, 16 sixteenth,
 * 32; a trailing '.' makes it dotted (x 1.5). Tempo is quarter notes per minute.
 * Each sounding note is followed by a short silence (POS_SOUND_GAP_MS, taken from
 * its own length) so repeated pitches are heard as separate notes.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pos_api.h"
#include "pos_services.h"

#ifdef __cplusplus
extern "C" {
#endif

#define POS_SOUND_MAX_NOTES 256     ///< per melody (pos_app_play, tunes, cues)
#define POS_SOUND_CUE_MAX 128       ///< buffer for one system cue / tune (fades and clicks are many short notes)
#define POS_SOUND_MAX_TUNE_MS 3000  ///< every boot / shutdown tune
#define POS_SOUND_GAP_MS 20         ///< silence after each note of a score

/* App API limits (pos_api.h): tones 70..6000 Hz, notes 10..2000 ms. */
#define POS_SOUND_APP_HZ_MIN 70
#define POS_SOUND_APP_HZ_MAX 6000
#define POS_SOUND_APP_MS_MIN 10
#define POS_SOUND_APP_MS_MAX 2000
/* What pos_hal_buzzer_tone() accepts (the driver itself clamps to 70..6000). */
#define POS_SOUND_HAL_HZ_MIN 100
#define POS_SOUND_HAL_HZ_MAX 6000

/// Frequency of a note name ("A4" = 440, "C#5", "Eb3"), rounded to whole Hz.
/// 0 for "R" (rest), -1 for anything else (bad letter, accidental or octave 0..8).
int pos_sound_note_hz(const char* name);

/// Parse a score at `bpm` quarter notes per minute into at most `max` notes.
/// Returns the number of notes, or -1 on a bad token, bpm out of 30..400, or too
/// many notes.
int pos_sound_parse(const char* score, int bpm, PosNote* out, int max);

/// Total length in ms.
uint32_t pos_sound_total_ms(const PosNote* notes, int count);

/// The score and tempo of a tune (boot or shutdown variant). NULL for PosTuneNone,
/// an unknown tune, and PosTuneOriginal (built in code: it uses a fade, see .c).
const char* pos_sound_tune_score(PosTune tune, bool shutdown, int* bpm);
/// The tune as notes; 0 for PosTuneNone / unknown, -1 if the table is broken.
int pos_sound_tune_notes(PosTune tune, bool shutdown, PosNote* out, int max);
/// Notes of a short cue (Key, Lock, Unlock, Notice, Error, BatteryLow); 0 for
/// Boot / Shutdown (those are tunes, chosen by the settings) and unknown cues.
int pos_sound_cue_notes(PosSoundCue cue, PosNote* out, int max);

/* ---- App API checks ---- */

/// pos_app_beep(): true if 70..6000 Hz and 10..2000 ms.
bool pos_sound_beep_ok(uint32_t freq_hz, uint32_t ms);
/// pos_app_play(): 1..256 notes, each a rest (0 Hz) or 70..6000 Hz, 10..2000 ms.
bool pos_sound_notes_ok(const PosNote* notes, int count);
/// Frequency handed to pos_hal_buzzer_tone(): 70..99 Hz are raised to 100 Hz.
uint32_t pos_sound_hal_hz(uint32_t freq_hz);

/* ---- Priority ---- */

typedef enum {
    PosSoundClassNone = 0,   ///< nothing playing
    PosSoundClassKey,        ///< key click
    PosSoundClassCue,        ///< lock, unlock, notice, error, battery low
    PosSoundClassApp,        ///< the running app's beep / melody
    PosSoundClassTune,       ///< boot / shutdown tune, settings preview
} PosSoundClass;

/// Class of a system cue.
PosSoundClass pos_sound_cue_class(PosSoundCue cue);

/// Whether `incoming` replaces what is playing (`playing`); false drops it.
///   - a key click never interrupts anything but another key click;
///   - an app sound does not interrupt a boot / shutdown tune;
///   - every other cue, and tunes, replace whatever is playing.
bool pos_sound_accepts(PosSoundClass playing, PosSoundClass incoming);

#ifdef __cplusplus
}
#endif
