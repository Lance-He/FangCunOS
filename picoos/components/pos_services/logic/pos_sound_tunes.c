/*
 * Pure parts of the sound service (M3 spec §6). See pos_sound_tunes.h.
 *
 * All melodies below are public-domain compositions, transcribed by hand for this
 * file (no recording or existing score file was copied):
 *   - Ode to Joy: L. van Beethoven, Symphony No. 9, 4th movement (1824);
 *   - Für Elise: L. van Beethoven, Bagatelle WoO 59 (1810);
 *   - Gran Vals: F. Tárrega (1902), the phrase later used as a phone ringtone.
 * The PicoOS jingles are original.
 *
 * Sound design 2026-12-18, chosen by the user from PC renderings
 * (tools/sound_preview.py, docs/sound_preview/round2.html): short, low and calm
 * (about 440..800 Hz), no melodies for the system cues.
 *   - fade: the buzzer has no volume control, so a "fading" tone is cut into
 *     10 ms windows whose sounding share shrinks (10/10 .. 1/10);
 *   - click: 2 ms bright transient + 3 ms body, a mechanical tick;
 *   - hiss: 1 ms tones at pseudo-random pitches, the "嚓" of a latch.
 * The classical tunes are back in their written octave (the 2026-12-16 octave-up
 * version was judged shrill).
 */
#include "pos_sound_tunes.h"

#include <stddef.h>
#include <string.h>

/* ---- Note names ---- */

/// Octave 4 in 1/100 Hz (equal temperament, A4 = 440 Hz), C .. B.
static const uint32_t k_oct4_centihz[12] = {
    26163, 27718, 29366, 31113, 32963, 34923, 36999, 39200, 41530, 44000, 46616, 49388,
};

/// Semitone index of a letter in C major, -1 if not a note letter.
static int letter_semitone(char c) {
    switch (c) {
        case 'C': return 0;
        case 'D': return 2;
        case 'E': return 4;
        case 'F': return 5;
        case 'G': return 7;
        case 'A': return 9;
        case 'B': return 11;
        default: return -1;
    }
}

/// Parse [A-G][#|b]<0-8> from s[0..len). -1 bad, 0 rest ("R"), else Hz.
static int note_hz_n(const char* s, size_t len) {
    if (len == 1 && s[0] == 'R') return 0;
    if (len < 2 || len > 3) return -1;
    int semi = letter_semitone(s[0]);
    if (semi < 0) return -1;
    size_t i = 1;
    if (len == 3) {
        if (s[1] == '#') {
            semi++;
        } else if (s[1] == 'b') {
            semi--;
        } else {
            return -1;
        }
        i = 2;
    }
    if (s[i] < '0' || s[i] > '8') return -1;
    int octave = s[i] - '0';
    if (semi < 0) {          // Cb -> B of the octave below
        semi += 12;
        octave--;
    } else if (semi > 11) {  // B# -> C of the octave above
        semi -= 12;
        octave++;
    }
    if (octave < 0 || octave > 8) return -1;
    uint32_t v = k_oct4_centihz[semi];
    if (octave >= 4) {
        v <<= (unsigned)(octave - 4);
    } else {
        const unsigned k = (unsigned)(4 - octave);
        v = (v + (1u << (k - 1))) >> k;
    }
    return (int)((v + 50) / 100);
}

int pos_sound_note_hz(const char* name) {
    if (name == NULL) return -1;
    return note_hz_n(name, strlen(name));
}

/* ---- Scores ---- */

/// Length token "<n>[.]" -> ms at `bpm`; -1 if bad.
static int length_ms(const char* s, size_t len, int bpm) {
    bool dotted = false;
    if (len > 0 && s[len - 1] == '.') {
        dotted = true;
        len--;
    }
    int n = 0;
    if (len == 0 || len > 2) return -1;
    for (size_t i = 0; i < len; i++) {
        if (s[i] < '0' || s[i] > '9') return -1;
        n = n * 10 + (s[i] - '0');
    }
    if (n != 1 && n != 2 && n != 4 && n != 8 && n != 16 && n != 32) return -1;
    // A quarter lasts 60000 / bpm ms; a 1/n note lasts 4 / n quarters.
    int ms = (240000 / n + bpm / 2) / bpm;
    if (dotted) ms += ms / 2;
    return ms;
}

int pos_sound_parse(const char* score, int bpm, PosNote* out, int max) {
    if (score == NULL || out == NULL || bpm < 30 || bpm > 400) return -1;
    int count = 0;
    const char* p = score;
    for (;;) {
        while (*p == ' ') p++;
        if (*p == '\0') break;
        const char* tok = p;
        while (*p != '\0' && *p != ' ') p++;
        const char* slash = memchr(tok, '/', (size_t)(p - tok));
        if (slash == NULL) return -1;
        const char* end = p;
        const bool slur = end > slash + 1 && end[-1] == '~';
        if (slur) end--;
        const int hz = note_hz_n(tok, (size_t)(slash - tok));
        const int ms = length_ms(slash + 1, (size_t)(end - slash - 1), bpm);
        if (hz < 0 || ms < 0 || ms > 0xFFFF) return -1;
        if (hz == 0 && slur) return -1;  // a rest has no gap to drop
        if (hz == 0 || slur) {
            if (count >= max) return -1;
            out[count++] = (PosNote){(uint16_t)hz, (uint16_t)ms};
        } else {
            if (ms <= POS_SOUND_GAP_MS || count + 2 > max) return -1;
            out[count++] = (PosNote){(uint16_t)hz, (uint16_t)(ms - POS_SOUND_GAP_MS)};
            out[count++] = (PosNote){0, POS_SOUND_GAP_MS};
        }
    }
    return count;
}

uint32_t pos_sound_total_ms(const PosNote* notes, int count) {
    uint32_t t = 0;
    for (int i = 0; i < count; i++) t += notes[i].ms;
    return t;
}

/* ---- Tunes ---- */

typedef struct {
    const char* score;
    int bpm;
} Score;

// [tune][0 = boot, 1 = shutdown]
static const Score k_tunes[PosTuneCount][2] = {
    [PosTuneNone] = {{NULL, 0}, {NULL, 0}},
    // PicoOS boot / shutdown: built in code (fade), see original_notes().
    [PosTuneOriginal] = {{NULL, 0}, {NULL, 0}},
    // Ode to Joy: the first line of the theme, ending on the open D (boot) /
    // the answering line that closes on C (shutdown).
    [PosTuneOdeToJoy] = {
        {"E5/8 E5/8 F5/8 G5/8 G5/8 F5/8 E5/8 D5/8 C5/8 C5/8 D5/8 E5/8 E5/8. D5/16 D5/4", 170},
        {"E5/8 E5/8 F5/8 G5/8 G5/8 F5/8 E5/8 D5/8 C5/8 C5/8 D5/8 E5/8 D5/8. C5/16 C5/4", 170},
    },
    // Für Elise: the opening E-D#-E-D#-E-B-D-C-A and its rising answer C-E-A-B
    // (boot) / the opening alone, slower, resting on A (shutdown).
    [PosTuneFurElise] = {
        {"E5/16 D#5/16 E5/16 D#5/16 E5/16 B4/16 D5/16 C5/16 A4/8 R/16 C4/16 E4/16 A4/16 B4/8", 120},
        {"E5/16 D#5/16 E5/16 D#5/16 E5/16 B4/16 D5/16 C5/16 A4/4.", 100},
    },
    // Gran Vals: the four-bar phrase in A major (boot) / its last bar, slower,
    // ending on a long A (shutdown).
    [PosTuneGrandeValse] = {
        {"E6/8 D6/8 F#5/4 G#5/4 C#6/8 B5/8 D5/4 E5/4 B5/8 A5/8 C#5/4 E5/4 A5/2", 230},
        {"B5/8 A5/8 C#5/4 E5/4 A5/2.", 150},
    },
};

const char* pos_sound_tune_score(PosTune tune, bool shutdown, int* bpm) {
    if ((int)tune <= PosTuneNone || (int)tune >= PosTuneCount) return NULL;
    const Score* s = &k_tunes[tune][shutdown ? 1 : 0];
    if (bpm != NULL) *bpm = s->bpm;
    return s->score;
}

/* ---- Effects (2026-12-18) ---- */

#define FADE_WINDOW_MS 10

/// Append one note; -1 stays -1 (no room).
static int put(PosNote* out, int n, int max, uint32_t hz, uint32_t ms) {
    if (n < 0 || ms == 0) return n;
    if (out == NULL || n >= max) return -1;
    out[n] = (PosNote){(uint16_t)hz, (uint16_t)ms};
    return n + 1;
}

/// `hz` fading out over `ms`: per 10 ms window the tone sounds 10, 9 .. 1 ms.
static int put_fade(PosNote* out, int n, int max, uint32_t hz, uint32_t ms) {
    const int steps = ms / FADE_WINDOW_MS > 0 ? (int)(ms / FADE_WINDOW_MS) : 1;
    for (int k = 0; k < steps; k++) {
        int on = (FADE_WINDOW_MS * (steps - k) + steps / 2) / steps;
        if (on < 1) on = 1;
        n = put(out, n, max, hz, (uint32_t)on);
        n = put(out, n, max, 0, (uint32_t)(FADE_WINDOW_MS - on));
    }
    return n;
}

/// A hiss of `ms` 1 ms tones at pseudo-random pitches in lo..hi-1 (fixed seed:
/// the same sound every time, the one that was auditioned).
static int put_hiss(PosNote* out, int n, int max, uint32_t ms, uint32_t lo, uint32_t hi, uint32_t seed) {
    uint32_t x = seed;
    for (uint32_t i = 0; i < ms; i++) {
        x = (x * 1103515245u + 12345u) & 0x7FFFFFFFu;
        n = put(out, n, max, lo + x % (hi - lo), 1);
    }
    return n;
}

/// A mechanical tick: 2 ms bright transient, then 3 ms body.
static int put_click(PosNote* out, int n, int max, uint32_t bright, uint32_t body) {
    n = put(out, n, max, bright, 2);
    return put(out, n, max, body, 3);
}

/// PicoOS boot: C5, then G5 fading ("点亮余音", 450 ms). Shutdown: the mirror,
/// G5 then a fading C5 ("收起余音", 450 ms).
static int original_notes(bool shutdown, PosNote* out, int max) {
    int n = put(out, 0, max, shutdown ? 784 : 523, 90);
    n = put(out, n, max, 0, 40);
    return put_fade(out, n, max, shutdown ? 523 : 784, 320);
}

int pos_sound_tune_notes(PosTune tune, bool shutdown, PosNote* out, int max) {
    if (tune == PosTuneOriginal) return original_notes(shutdown, out, max);
    int bpm = 0;
    const char* score = pos_sound_tune_score(tune, shutdown, &bpm);
    if (score == NULL) return 0;
    return pos_sound_parse(score, bpm, out, max);
}

/* ---- Cues ---- */

int pos_sound_cue_notes(PosSoundCue cue, PosNote* out, int max) {
    int n = 0;
    switch (cue) {
        case PosSoundKey:  // C5, 12 ms
            n = put(out, 0, max, 523, 12);
            break;
        case PosSoundLock:  // "咔嚓": a clear tick, then the bolt's low hiss (63 ms)
            n = put_click(out, 0, max, 1800, 700);
            n = put(out, n, max, 0, 40);
            n = put_hiss(out, n, max, 18, 500, 1500, 11);
            break;
        case PosSoundUnlock:  // "嚓咔": a brighter hiss, then the tick (55 ms)
            n = put_hiss(out, 0, max, 15, 900, 2400, 23);
            n = put(out, n, max, 0, 35);
            n = put_click(out, n, max, 2000, 900);
            break;
        case PosSoundNotice:  // C5, three soft taps
            for (int i = 0; i < 3; i++) {
                if (i > 0) n = put(out, n, max, 0, 60);
                n = put(out, n, max, 523, 40);
            }
            break;
        case PosSoundError:  // A4 twice
            n = put(out, 0, max, 440, 70);
            n = put(out, n, max, 0, 60);
            n = put(out, n, max, 440, 70);
            break;
        case PosSoundBatteryLow:  // A4, three short and flat
            for (int i = 0; i < 3; i++) {
                if (i > 0) n = put(out, n, max, 0, 60);
                n = put(out, n, max, 440, 40);
            }
            break;
        default:
            return 0;
    }
    return n;
}

/* ---- App API checks ---- */

bool pos_sound_beep_ok(uint32_t freq_hz, uint32_t ms) {
    return freq_hz >= POS_SOUND_APP_HZ_MIN && freq_hz <= POS_SOUND_APP_HZ_MAX && ms >= POS_SOUND_APP_MS_MIN &&
           ms <= POS_SOUND_APP_MS_MAX;
}

bool pos_sound_notes_ok(const PosNote* notes, int count) {
    if (notes == NULL || count < 1 || count > POS_SOUND_MAX_NOTES) return false;
    for (int i = 0; i < count; i++) {
        const PosNote n = notes[i];
        if (n.ms < POS_SOUND_APP_MS_MIN || n.ms > POS_SOUND_APP_MS_MAX) return false;
        if (n.freq_hz != 0 && (n.freq_hz < POS_SOUND_APP_HZ_MIN || n.freq_hz > POS_SOUND_APP_HZ_MAX)) return false;
    }
    return true;
}

uint32_t pos_sound_hal_hz(uint32_t freq_hz) {
    if (freq_hz < POS_SOUND_HAL_HZ_MIN) return POS_SOUND_HAL_HZ_MIN;
    if (freq_hz > POS_SOUND_HAL_HZ_MAX) return POS_SOUND_HAL_HZ_MAX;
    return freq_hz;
}

/* ---- Priority ---- */

PosSoundClass pos_sound_cue_class(PosSoundCue cue) {
    switch (cue) {
        case PosSoundKey: return PosSoundClassKey;
        case PosSoundBoot:
        case PosSoundShutdown: return PosSoundClassTune;
        default: return PosSoundClassCue;
    }
}

bool pos_sound_accepts(PosSoundClass playing, PosSoundClass incoming) {
    switch (incoming) {
        case PosSoundClassNone: return false;
        case PosSoundClassKey: return playing == PosSoundClassNone || playing == PosSoundClassKey;
        case PosSoundClassApp: return playing != PosSoundClassTune;
        default: return true;  // cues and tunes replace whatever is playing
    }
}
