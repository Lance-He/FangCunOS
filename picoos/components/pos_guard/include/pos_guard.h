/*
 * PicoOS safety gate (pos_guard).
 *
 * The panel power parameters are factory-written into the PMU. Rewriting them, or
 * the PMIC rail configuration, can permanently damage the hardware. This component
 * intercepts the dangerous driver entry points at link time (-Wl,--wrap), without
 * touching the vendored driver sources. See docs/03_design/PicoOS_技术方案.md, ch. 4.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Board default VCOM (mV). Equals READ_PICO_VCOM_MV in the vendored read_pico_init.c;
/// tools/check_redlines.py verifies the two stay in step.
#define POS_GUARD_BOARD_DEFAULT_VCOM_MV 1290

/// Number of symbols wrapped at link time.
#define POS_GUARD_WRAPPED_COUNT 20

/// Gate self-test. Causes no I2C traffic and never reaches a real driver function.
/// 1. Checks that every intercepted symbol really resolves to its wrapper.
/// 2. Checks that the policy functions deny known-forbidden and allow known-good inputs.
/// 3. Only if 1 passed: calls the wrappers themselves with forbidden arguments and
///    checks that each one refuses. Once sealed, the sealed entry points are included.
/// Run it twice: before the factory VCOM is read, and again after the VCOM load and
/// pos_guard_seal(), so the "factory value known" and "sealed" branches are covered.
bool pos_guard_selftest(void);

/// Close the I2C bus and chip handles to new users. Call once, after board bring-up
/// (all drivers initialised). Irreversible for this boot. Afterwards:
///   read_pico_i2c_bus(), read_pico_sy7636a(), read_pico_fca9555()  -> NULL
///   sy7636a_init(), fca9555_init(), i2c_new_master_bus(),
///   i2c_master_bus_add_device(), i2c_master_get_bus_handle()        -> ESP_ERR_NOT_ALLOWED
/// A driver that failed to initialise before the seal cannot be retried in this boot.
void pos_guard_seal(void);
bool pos_guard_sealed(void);

/// Factory VCOM (mV) read through read_pico_pmu_vcom_get() during this boot; 0 if none.
int pos_guard_factory_vcom_mv(void);

/// Calls denied since boot (refusals the self-test provokes on purpose are not counted).
uint32_t pos_guard_denied_count(void);

/// Pure policy queries, no side effects.
bool pos_guard_pmu_cmd_allowed(uint16_t code);
bool pos_guard_vcom_allowed(int mv);
bool pos_guard_ioe_config_allowed(int port, uint8_t value);

#ifdef __cplusplus
}
#endif
