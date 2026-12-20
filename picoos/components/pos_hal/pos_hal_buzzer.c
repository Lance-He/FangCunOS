/*
 * pos_hal_buzzer: tones through the official buzzer driver only. GPIO2 and its PWM
 * are never touched here.
 */
#include "pos_hal_buzzer.h"

#include "read_pico_buzzer.h"

#define TONE_HZ_MIN 100u
#define TONE_HZ_MAX 8000u
#define TONE_MS_MIN 1u
#define TONE_MS_MAX 2000u

esp_err_t pos_hal_buzzer_tone(uint32_t frequency_hz, uint32_t duration_ms) {
    if (frequency_hz < TONE_HZ_MIN || frequency_hz > TONE_HZ_MAX) return ESP_ERR_INVALID_ARG;
    if (duration_ms < TONE_MS_MIN || duration_ms > TONE_MS_MAX) return ESP_ERR_INVALID_ARG;
    // Note: the official driver clamps the frequency to 70..6000 Hz.
    return read_pico_buzzer_tone(frequency_hz, duration_ms);
}

esp_err_t pos_hal_buzzer_stop(void) {
    return read_pico_buzzer_score_stop();
}
