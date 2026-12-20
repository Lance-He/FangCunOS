/*
 * Host tests for logic/fc_sound_tunes.c (M3 spec §6): note names, scores, tune
 * lengths, cue shapes, app API limits and the priority rule.
 */
#include <string.h>

#include "fc_sound_tunes.h"
#include "fc_test.h"

#define EQ(got, want) \
    do { \
        const long g_ = (long)(got); \
        const long w_ = (long)(want); \
        FC_EXPECT_EQ_INT(g_, w_); \
    } while (0)
#define OK(cond) \
    do { \
        const bool ok_ = (cond); \
        FC_EXPECT(ok_); \
    } while (0)

FC_TEST(note_names_to_hz) {
    EQ(fc_sound_note_hz("A4"), 440);
    EQ(fc_sound_note_hz("A5"), 880);
    EQ(fc_sound_note_hz("A3"), 220);
    EQ(fc_sound_note_hz("A0"), 28);    // 27.5
    EQ(fc_sound_note_hz("C4"), 262);   // 261.63
    EQ(fc_sound_note_hz("C8"), 4186);
    EQ(fc_sound_note_hz("E6"), 1319);
    EQ(fc_sound_note_hz("D#5"), 622);
    EQ(fc_sound_note_hz("Eb5"), 622);  // the same key
    EQ(fc_sound_note_hz("F#5"), 740);
    EQ(fc_sound_note_hz("Bb3"), 233);
    EQ(fc_sound_note_hz("B#4"), 523);  // = C5
    EQ(fc_sound_note_hz("Cb5"), 494);  // = B4
    EQ(fc_sound_note_hz("R"), 0);
    // Every semitone from C1 to B7 rises.
    static const char* const k_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    int prev = 0;
    bool rising = true;
    for (int oct = 1; oct <= 7; oct++) {
        for (int s = 0; s < 12; s++) {
            char name[4];
            strcpy(name, k_names[s]);
            name[strlen(name) + 1] = '\0';
            name[strlen(name)] = (char)('0' + oct);
            const int hz = fc_sound_note_hz(name);
            if (hz <= prev) rising = false;
            prev = hz;
        }
    }
    OK(rising);
}

FC_TEST(bad_note_names) {
    static const char* const k_bad[] = {"", "H4", "a4", "A", "A9", "A-1", "C##4", "Cb0", "B#8", "A44", "Ax4", "r", "R1"};
    for (size_t i = 0; i < sizeof(k_bad) / sizeof(k_bad[0]); i++) {
        if (fc_sound_note_hz(k_bad[i]) != -1) EQ((int)i, -1);
    }
    EQ(fc_sound_note_hz(NULL), -1);
}

FC_TEST(parse_scores) {
    FcNote n[16];
    // 120 bpm: quarter 500 ms, eighth 250, dotted quarter 750; each note leaves a gap.
    EQ(fc_sound_parse("A4/4 R/8 C5/4.", 120, n, 16), 5);
    EQ(n[0].freq_hz, 440);
    EQ(n[0].ms, 500 - FC_SOUND_GAP_MS);
    EQ(n[1].freq_hz, 0);
    EQ(n[1].ms, FC_SOUND_GAP_MS);
    EQ(n[2].freq_hz, 0);
    EQ(n[2].ms, 250);
    EQ(n[3].freq_hz, 523);
    EQ(n[3].ms, 750 - FC_SOUND_GAP_MS);
    EQ(fc_sound_total_ms(n, 5), 500 + 250 + 750);
    EQ(fc_sound_parse("  E5/16   E5/16 ", 120, n, 16), 4);  // extra spaces
    EQ(fc_sound_parse("", 120, n, 16), 0);
    // Errors: bad name, missing length, bad length, tempo, and too many notes.
    static const char* const k_bad[] = {"Q4/4", "A4", "A4/", "A4/3", "A4/64", "A4/4..", "A4/x", "/4", "A4/4/4"};
    for (size_t i = 0; i < sizeof(k_bad) / sizeof(k_bad[0]); i++) {
        if (fc_sound_parse(k_bad[i], 120, n, 16) != -1) EQ((int)i, -1);
    }
    EQ(fc_sound_parse("A4/4", 29, n, 16), -1);
    EQ(fc_sound_parse("A4/4", 401, n, 16), -1);
    EQ(fc_sound_parse("A4/4 A4/4", 120, n, 3), -1);
    EQ(fc_sound_parse("A4/32", 400, n, 16), -1);  // 19 ms: no room for the gap
    EQ(fc_sound_parse(NULL, 120, n, 16), -1);
    // '~' slurs: the note keeps its full length and no gap follows it.
    EQ(fc_sound_parse("C6/8~ D6/8", 120, n, 16), 3);
    EQ(n[0].freq_hz, 1047);
    EQ(n[0].ms, 250);
    EQ(n[1].freq_hz, 1175);
    EQ(n[1].ms, 250 - FC_SOUND_GAP_MS);
    EQ(fc_sound_parse("R/8~", 120, n, 16), -1);  // a rest cannot be slurred
}

/// The last note that sounds (fades end in rests).
static int last_tone(const FcNote* n, int count) {
    for (int i = count - 1; i >= 0; i--) {
        if (n[i].freq_hz != 0) return n[i].freq_hz;
    }
    return 0;
}

static int tones_of(const FcNote* n, int count) {
    int tones = 0;
    for (int i = 0; i < count; i++) tones += n[i].freq_hz != 0;
    return tones;
}

FC_TEST(tunes_within_limits) {
    FcNote n[FC_SOUND_MAX_NOTES];
    for (int t = FcTuneOriginal; t < FcTuneCount; t++) {
        for (int sd = 0; sd < 2; sd++) {
            const int count = fc_sound_tune_notes((FcTune)t, sd == 1, n, FC_SOUND_MAX_NOTES);
            const uint32_t ms = fc_sound_total_ms(n, count > 0 ? count : 0);
            const int id = t * 10 + sd;
            // Builds, fits the cue buffer of fc_sound.c, lasts 0.3..3 s.
            if (count <= 0 || count > FC_SOUND_CUE_MAX || ms > FC_SOUND_MAX_TUNE_MS || ms < 300) EQ(id, -1);
            // Every sounding note is something the buzzer can play.
            for (int i = 0; i < count; i++) {
                if (n[i].freq_hz != 0 && (n[i].freq_hz < FC_SOUND_HAL_HZ_MIN || n[i].freq_hz > FC_SOUND_HAL_HZ_MAX)) {
                    EQ(id, -2);
                }
            }
        }
    }
    // The FangCunOS sounds (2026-12-18): boot C5 then a fading G5, shutdown the
    // mirror; 450 ms each.
    int c = fc_sound_tune_notes(FcTuneOriginal, false, n, FC_SOUND_MAX_NOTES);
    EQ(fc_sound_total_ms(n, c), 450);
    EQ(n[0].freq_hz, 523);
    EQ(last_tone(n, c), 784);
    c = fc_sound_tune_notes(FcTuneOriginal, true, n, FC_SOUND_MAX_NOTES);
    EQ(fc_sound_total_ms(n, c), 450);
    EQ(n[0].freq_hz, 784);
    EQ(last_tone(n, c), 523);
    // The fade really thins out: the first window sounds 10 ms, the last 1 ms.
    EQ(n[2].ms, 10);
    EQ(n[c - 2].ms, 1);
    EQ(fc_sound_tune_notes(FcTuneOriginal, false, n, 8), -1);  // does not fit
    OK(fc_sound_tune_score(FcTuneOriginal, false, NULL) == NULL);  // built in code
    // Für Elise starts E5 D#5 E5 D#5 E5 B4 D5 C5 A4 (its written octave).
    c = fc_sound_tune_notes(FcTuneFurElise, false, n, FC_SOUND_MAX_NOTES);
    static const int k_elise[] = {659, 622, 659, 622, 659, 494, 587, 523, 440};
    EQ(c, 27);
    for (int i = 0; i < 9; i++) EQ(n[2 * i].freq_hz, k_elise[i]);
    // None plays nothing.
    EQ(fc_sound_tune_notes(FcTuneNone, false, n, FC_SOUND_MAX_NOTES), 0);
    EQ(fc_sound_tune_notes((FcTune)99, false, n, FC_SOUND_MAX_NOTES), 0);
    OK(fc_sound_tune_score(FcTuneNone, true, NULL) == NULL);
}

FC_TEST(cue_shapes) {
    FcNote n[FC_SOUND_CUE_MAX];
    const int max = FC_SOUND_CUE_MAX;
    EQ(fc_sound_cue_notes(FcSoundKey, n, max), 1);  // C5, 12 ms
    EQ(n[0].freq_hz, 523);
    EQ(n[0].ms, 12);
    // Lock "咔嚓": starts with the 2 ms tick, 63 ms in all.
    int c = fc_sound_cue_notes(FcSoundLock, n, max);
    OK(c > 3);
    EQ(n[0].ms, 2);
    OK(n[0].freq_hz > n[1].freq_hz);
    EQ(fc_sound_total_ms(n, c), 63);
    // Unlock "嚓咔": ends with the tick, 55 ms in all.
    c = fc_sound_cue_notes(FcSoundUnlock, n, max);
    OK(c > 3);
    EQ(n[c - 2].ms, 2);
    EQ(n[c - 1].ms, 3);
    OK(n[c - 2].freq_hz > n[c - 1].freq_hz);
    EQ(fc_sound_total_ms(n, c), 55);
    // The same every time (fixed seed).
    FcNote again[FC_SOUND_CUE_MAX];
    EQ(fc_sound_cue_notes(FcSoundUnlock, again, max), c);
    for (int i = 0; i < c; i++) EQ(again[i].freq_hz, n[i].freq_hz);
    // Notice: C5 three times.
    c = fc_sound_cue_notes(FcSoundNotice, n, max);
    EQ(tones_of(n, c), 3);
    EQ(n[0].freq_hz, 523);
    EQ(last_tone(n, c), 523);
    // Error: A4 twice.
    c = fc_sound_cue_notes(FcSoundError, n, max);
    EQ(c, 3);
    EQ(n[0].freq_hz, 440);
    EQ(n[2].freq_hz, 440);
    // Battery low: A4 three short.
    c = fc_sound_cue_notes(FcSoundBatteryLow, n, max);
    EQ(c, 5);
    EQ(tones_of(n, c), 3);
    EQ(n[0].freq_hz, 440);
    EQ(fc_sound_cue_notes(FcSoundBoot, n, max), 0);  // tunes come from the settings
    EQ(fc_sound_cue_notes(FcSoundShutdown, n, max), 0);
    EQ(fc_sound_cue_notes(FcSoundBatteryLow, n, 4), -1);  // does not fit
    EQ(fc_sound_cue_notes(FcSoundLock, n, 8), -1);
    for (int cue = 0; cue < FcSoundBoot; cue++) {
        const int k = fc_sound_cue_notes((FcSoundCue)cue, n, max);
        if (k <= 0 || fc_sound_total_ms(n, k) > 500) EQ(cue, -1);  // cues are short
        for (int i = 0; i < k; i++) {
            if (n[i].freq_hz != 0 && (n[i].freq_hz < FC_SOUND_HAL_HZ_MIN || n[i].freq_hz > FC_SOUND_HAL_HZ_MAX)) {
                EQ(cue, -2);
            }
        }
    }
}

FC_TEST(app_limits) {
    OK(fc_sound_beep_ok(70, 10));
    OK(fc_sound_beep_ok(6000, 2000));
    OK(fc_sound_beep_ok(440, 100));
    OK(!fc_sound_beep_ok(69, 100));
    OK(!fc_sound_beep_ok(6001, 100));
    OK(!fc_sound_beep_ok(0, 100));
    OK(!fc_sound_beep_ok(440, 9));
    OK(!fc_sound_beep_ok(440, 2001));
    OK(!fc_sound_beep_ok(0xFFFFFFFFu, 0xFFFFFFFFu));
    FcNote ok[3] = {{440, 100}, {0, 10}, {6000, 2000}};
    OK(fc_sound_notes_ok(ok, 3));
    OK(!fc_sound_notes_ok(NULL, 1));
    OK(!fc_sound_notes_ok(ok, 0));
    OK(!fc_sound_notes_ok(ok, -1));
    static FcNote many[FC_SOUND_MAX_NOTES + 1];
    for (int i = 0; i <= FC_SOUND_MAX_NOTES; i++) many[i] = (FcNote){440, 10};
    OK(fc_sound_notes_ok(many, FC_SOUND_MAX_NOTES));
    OK(!fc_sound_notes_ok(many, FC_SOUND_MAX_NOTES + 1));
    FcNote bad[1] = {{69, 100}};
    OK(!fc_sound_notes_ok(bad, 1));
    bad[0] = (FcNote){7000, 100};
    OK(!fc_sound_notes_ok(bad, 1));
    bad[0] = (FcNote){0, 5};   // a rest still needs a valid length
    OK(!fc_sound_notes_ok(bad, 1));
    bad[0] = (FcNote){440, 2001};
    OK(!fc_sound_notes_ok(bad, 1));
    // The HAL takes 100..6000 Hz: 70..99 are raised.
    EQ(fc_sound_hal_hz(70), 100);
    EQ(fc_sound_hal_hz(440), 440);
    EQ(fc_sound_hal_hz(6000), 6000);
}

FC_TEST(priority_rules) {
    // Key clicks: only into silence or over another click.
    OK(fc_sound_accepts(FcSoundClassNone, FcSoundClassKey));
    OK(fc_sound_accepts(FcSoundClassKey, FcSoundClassKey));
    OK(!fc_sound_accepts(FcSoundClassTune, FcSoundClassKey));  // boot / shutdown not interrupted
    OK(!fc_sound_accepts(FcSoundClassCue, FcSoundClassKey));
    OK(!fc_sound_accepts(FcSoundClassApp, FcSoundClassKey));
    // Other cues and tunes replace anything.
    static const FcSoundClass k_all[] = {FcSoundClassNone, FcSoundClassKey, FcSoundClassCue, FcSoundClassApp,
                                          FcSoundClassTune};
    for (int i = 0; i < 5; i++) {
        OK(fc_sound_accepts(k_all[i], FcSoundClassCue));
        OK(fc_sound_accepts(k_all[i], FcSoundClassTune));
        OK(!fc_sound_accepts(k_all[i], FcSoundClassNone));
    }
    // App sound: anything but a boot / shutdown tune.
    OK(fc_sound_accepts(FcSoundClassNone, FcSoundClassApp));
    OK(fc_sound_accepts(FcSoundClassApp, FcSoundClassApp));
    OK(fc_sound_accepts(FcSoundClassCue, FcSoundClassApp));
    OK(fc_sound_accepts(FcSoundClassKey, FcSoundClassApp));
    OK(!fc_sound_accepts(FcSoundClassTune, FcSoundClassApp));
    // Cue classes.
    EQ(fc_sound_cue_class(FcSoundKey), FcSoundClassKey);
    EQ(fc_sound_cue_class(FcSoundBoot), FcSoundClassTune);
    EQ(fc_sound_cue_class(FcSoundShutdown), FcSoundClassTune);
    EQ(fc_sound_cue_class(FcSoundLock), FcSoundClassCue);
    EQ(fc_sound_cue_class(FcSoundBatteryLow), FcSoundClassCue);
}

static const FcTestCase k_cases[] = {
    FC_CASE(note_names_to_hz), FC_CASE(bad_note_names), FC_CASE(parse_scores),  FC_CASE(tunes_within_limits),
    FC_CASE(cue_shapes),       FC_CASE(app_limits),     FC_CASE(priority_rules),
};
const FcTestSuite fc_svc_suite_sound = FC_SUITE("sound", k_cases);
