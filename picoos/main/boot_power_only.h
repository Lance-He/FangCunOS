/*
 * Boot without a display (gate self-test failed): only the power key works.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/// Never returns: a short power-key press (after the 2 s boot window) or 10
/// minutes without one powers the device off. The panel is never touched.
void boot_power_only_loop(void) __attribute__((noreturn));

#ifdef __cplusplus
}
#endif
