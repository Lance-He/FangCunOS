/*
 * System side of the sound service (M3 spec §6): what fc_api forwards the app
 * sound calls to, and the hook the loader calls when an app ends. Not part of the
 * app ABI; apps never see this file. The public part is fc_services.h "M3.4".
 */
#pragma once

#include <stdint.h>

#include "fc_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/// fc_app_beep(): 0, or -1 for a tone outside 70..6000 Hz / 10..2000 ms.
/// Silent (still 0) while sound is off or a boot / shutdown tune plays.
int fc_sound_app_beep(uint32_t freq_hz, uint32_t ms);
/// fc_app_play(): 0, or -1 for a bad list (NULL, count outside 1..256, a note out
/// of range). The notes are copied into system memory.
int fc_sound_app_play(const FcNote* notes, int count);
/// fc_app_sound_stop() and the end of an app: stop the app's sound, if it is the
/// one playing. System cues are left alone.
void fc_sound_app_stop(void);

#ifdef __cplusplus
}
#endif
