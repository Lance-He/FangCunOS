/*
 * Built-in desktop and boot screen (M2 spec §8).
 *
 * Contract header, written by the acceptance side.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/// Boot stages shown as five squares. Stage 1 (display) is complete when the boot
/// screen first appears.
typedef enum {
    BootStageDisplay = 1,
    BootStageStorage = 2,
    BootStageServices = 3,
    BootStageApps = 4,
    BootStageDesktop = 5,
} BootStage;

/// Draw the boot screen on the desktop canvas and show it (the boot's first
/// present: clear + full refresh from white). Needs pos_services_init_display().
void boot_screen_begin(void);
/// Mark `stage` complete: fill its square and show only that square (Fast).
void boot_screen_step(BootStage stage);

/// The desktop. Draws the home page (full refresh) and runs its event loop.
/// Never returns.
void desktop_run(void);

#ifdef __cplusplus
}
#endif
