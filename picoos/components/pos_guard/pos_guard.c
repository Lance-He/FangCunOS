/*
 * PicoOS safety gate: link-time wrappers around the driver entry points that can
 * alter panel power parameters.
 *
 * `-Wl,--wrap=sym` rewrites only undefined (cross-object) references. Calls the
 * drivers make to their own functions inside one object file are untouched, so the
 * official bring-up sequence runs unchanged; everything outside the drivers goes
 * through the wrappers below.
 *
 * Five kinds of wrapper:
 *   deny    - always refused
 *   filter  - forwarded only when the arguments match the policy
 *   observe - forwarded; the result is recorded (factory VCOM)
 *   once    - forwarded until it has succeeded once (chip driver init)
 *   sealed  - forwarded until pos_guard_seal(); refused afterwards (I2C bus and
 *             chip handles, so nothing outside the drivers can reach the PMIC, the
 *             IO expander or the PMU behind the gate's back)
 *
 * This file is the single place allowed to name the forbidden symbols
 * (tools/check_redlines.py enforces that).
 */

#include "pos_guard.h"

#include <stdatomic.h>
#include <stddef.h>

#include "epdiy.h"
#include "esp_attr.h"
#include "esp_err.h"
#include "esp_log.h"
#include "fca9555.h"
#include "read_pico_board.h"
#include "read_pico_pmu.h"
#include "read_pico_pmu_protocol.h"
#include "sy7636a.h"

static const char* TAG = "pos_guard";

/* ---- Policy data ---- */

// PMU commands the host may send. Everything else is refused, VCOM write above all.
static const uint16_t k_pmu_allowed[] = {
    PMU_CMD_PING,
    PMU_CMD_GET_EXTENDED_INFO,
    PMU_CMD_HOST_READY,
    PMU_CMD_TIME_SYNC,
    PMU_CMD_TIME_GET,
    PMU_CMD_ALARM_SET,
    PMU_CMD_ALARM_GET,
    PMU_CMD_BATTERY_SAMPLE,
    PMU_CMD_LED_SET,
    PMU_CMD_LED_OVERRIDE_CLEAR,
    PMU_CMD_ACTION_PREPARE,
    PMU_CMD_ACTION_COMMIT,
    PMU_CMD_ACTION_CANCEL,
    PMU_CMD_SHUTDOWN_READY,
    PMU_CMD_HOST_SOFT_SLEEP,
    PMU_CMD_HOST_REQUEST_OFF,
    PMU_CMD_HOST_REQUEST_RESET,
    PMU_CMD_EVENTS_CLEAR_ALL,
    PMU_CMD_CONFIG_GET,
    PMU_CMD_VCOM_GET,
    PMU_CMD_MAINT_GET_INFO,
};

// FCA9555 direction values the board support package uses for boot, sleep and wake.
// Mirrors IOE_CONFIG_* in the vendored read_pico_board.c (checked by check_redlines.py).
#define POS_GUARD_IOE_CFG_PORT0 0x64
#define POS_GUARD_IOE_CFG_PORT0_HOST_OFF 0x60
#define POS_GUARD_IOE_CFG_PORT1 0xFF
#define POS_GUARD_IOE_CFG_PORT1_SLEEP 0x00

static atomic_int s_factory_vcom_mv;
static atomic_uint s_denied;
// Denials provoked on purpose by the self-test; not reported by pos_guard_denied_count().
static atomic_uint s_selftest_denied;
static atomic_bool s_selftest_running;
static atomic_bool s_sealed;
static atomic_bool s_sy_inited;
static atomic_bool s_ioe_inited;

/* ---- Policy ---- */

bool pos_guard_pmu_cmd_allowed(uint16_t code) {
    for (size_t i = 0; i < sizeof(k_pmu_allowed) / sizeof(k_pmu_allowed[0]); i++) {
        if (k_pmu_allowed[i] == code) return true;
    }
    return false;
}

// Before the factory value is known, only the board default may be loaded (the
// driver's own bring-up does that once). Once the PMU has reported the factory
// value, that value is the only one accepted: loading the board default again
// would put a non-factory VCOM on the panel.
bool pos_guard_vcom_allowed(int mv) {
    const int factory = atomic_load(&s_factory_vcom_mv);
    if (factory != 0) return mv == factory;
    return mv == POS_GUARD_BOARD_DEFAULT_VCOM_MV;
}

bool pos_guard_ioe_config_allowed(int port, uint8_t value) {
    if (port == 0) {
        return value == POS_GUARD_IOE_CFG_PORT0 || value == POS_GUARD_IOE_CFG_PORT0_HOST_OFF;
    }
    if (port == 1) {
        return value == POS_GUARD_IOE_CFG_PORT1 || value == POS_GUARD_IOE_CFG_PORT1_SLEEP;
    }
    return false;
}

int pos_guard_factory_vcom_mv(void) {
    return atomic_load(&s_factory_vcom_mv);
}

uint32_t pos_guard_denied_count(void) {
    return (uint32_t)atomic_load(&s_denied);
}

void pos_guard_seal(void) {
    if (!atomic_exchange(&s_sealed, true)) {
        ESP_LOGI(TAG, "sealed: I2C bus and chip handles are closed to new users");
    }
}

bool pos_guard_sealed(void) {
    return atomic_load(&s_sealed);
}

static esp_err_t deny(const char* symbol, long arg) {
    if (atomic_load(&s_selftest_running)) {
        atomic_fetch_add(&s_selftest_denied, 1);
        return ESP_ERR_NOT_ALLOWED;
    }
    atomic_fetch_add(&s_denied, 1);
    ESP_LOGE(TAG, "DENIED %s (arg=%ld): panel power parameters are read-only", symbol, arg);
    return ESP_ERR_NOT_ALLOWED;
}

/* ---- Real symbols (provided by the linker for --wrap) ---- */

esp_err_t __real_read_pico_pmu_cmd(uint16_t code, const uint8_t* payload, uint8_t plen);
esp_err_t __real_read_pico_pmu_vcom_get(int* out_mv);
void __real_epd_set_vcom(uint16_t vcom);
esp_err_t __real_sy7636a_set_vcom(sy7636a_handle_t h, int mv);
esp_err_t __real_fca9555_set_config(fca9555_handle_t h, int port, uint8_t value);
esp_err_t __real_sy7636a_init(
    i2c_master_bus_handle_t bus_handle, const sy7636a_config_t* config, sy7636a_handle_t* handle
);
esp_err_t __real_fca9555_init(
    i2c_master_bus_handle_t bus_handle, const fca9555_config_t* config, fca9555_handle_t* handle
);
i2c_master_bus_handle_t __real_read_pico_i2c_bus(void);
sy7636a_handle_t __real_read_pico_sy7636a(void);
fca9555_handle_t __real_read_pico_fca9555(void);
esp_err_t __real_i2c_new_master_bus(
    const i2c_master_bus_config_t* bus_config, i2c_master_bus_handle_t* ret_bus_handle
);
esp_err_t __real_i2c_master_bus_add_device(
    i2c_master_bus_handle_t bus_handle, const i2c_device_config_t* dev_config,
    i2c_master_dev_handle_t* ret_handle
);
esp_err_t __real_i2c_master_get_bus_handle(
    i2c_port_num_t port_num, i2c_master_bus_handle_t* ret_handle
);

/* ---- Wrapper prototypes ---- */

esp_err_t __wrap_read_pico_pmu_vcom_set(int mv);
esp_err_t __wrap_sy7636a_set_vldo(sy7636a_handle_t h, sy7636a_vldo_t vldo);
esp_err_t __wrap_sy7636a_set_discharge(sy7636a_handle_t h, uint8_t bits);
esp_err_t __wrap_sy7636a_set_poweron_delay(
    sy7636a_handle_t h, uint8_t dly1_ms, uint8_t dly2_ms, uint8_t dly3_ms, uint8_t dly4_ms
);
esp_err_t __wrap_sy7636a_set_vcom_manual(sy7636a_handle_t h, bool manual);
esp_err_t __wrap_read_pico_toggle_vcomctl(void);
esp_err_t __wrap_fca9555_set_inversion(fca9555_handle_t h, int port, uint8_t value);
esp_err_t __wrap_read_pico_pmu_cmd(uint16_t code, const uint8_t* payload, uint8_t plen);
esp_err_t __wrap_read_pico_pmu_vcom_get(int* out_mv);
void __wrap_epd_set_vcom(uint16_t vcom);
esp_err_t __wrap_sy7636a_set_vcom(sy7636a_handle_t h, int mv);
esp_err_t __wrap_fca9555_set_config(fca9555_handle_t h, int port, uint8_t value);
esp_err_t __wrap_sy7636a_init(
    i2c_master_bus_handle_t bus_handle, const sy7636a_config_t* config, sy7636a_handle_t* handle
);
esp_err_t __wrap_fca9555_init(
    i2c_master_bus_handle_t bus_handle, const fca9555_config_t* config, fca9555_handle_t* handle
);
i2c_master_bus_handle_t __wrap_read_pico_i2c_bus(void);
sy7636a_handle_t __wrap_read_pico_sy7636a(void);
fca9555_handle_t __wrap_read_pico_fca9555(void);
esp_err_t __wrap_i2c_new_master_bus(
    const i2c_master_bus_config_t* bus_config, i2c_master_bus_handle_t* ret_bus_handle
);
esp_err_t __wrap_i2c_master_bus_add_device(
    i2c_master_bus_handle_t bus_handle, const i2c_device_config_t* dev_config,
    i2c_master_dev_handle_t* ret_handle
);
esp_err_t __wrap_i2c_master_get_bus_handle(
    i2c_port_num_t port_num, i2c_master_bus_handle_t* ret_handle
);

/* ---- deny ---- */

esp_err_t __wrap_read_pico_pmu_vcom_set(int mv) {
    return deny("read_pico_pmu_vcom_set", mv);
}

esp_err_t __wrap_sy7636a_set_vldo(sy7636a_handle_t h, sy7636a_vldo_t vldo) {
    (void)h;
    return deny("sy7636a_set_vldo", (long)vldo);
}

esp_err_t __wrap_sy7636a_set_discharge(sy7636a_handle_t h, uint8_t bits) {
    (void)h;
    return deny("sy7636a_set_discharge", bits);
}

esp_err_t __wrap_sy7636a_set_poweron_delay(
    sy7636a_handle_t h, uint8_t dly1_ms, uint8_t dly2_ms, uint8_t dly3_ms, uint8_t dly4_ms
) {
    (void)h;
    (void)dly2_ms;
    (void)dly3_ms;
    (void)dly4_ms;
    return deny("sy7636a_set_poweron_delay", dly1_ms);
}

esp_err_t __wrap_sy7636a_set_vcom_manual(sy7636a_handle_t h, bool manual) {
    (void)h;
    return deny("sy7636a_set_vcom_manual", manual);
}

esp_err_t __wrap_read_pico_toggle_vcomctl(void) {
    return deny("read_pico_toggle_vcomctl", 0);
}

esp_err_t __wrap_fca9555_set_inversion(fca9555_handle_t h, int port, uint8_t value) {
    (void)h;
    (void)port;
    return deny("fca9555_set_inversion", value);
}

/* ---- filter ---- */

esp_err_t __wrap_read_pico_pmu_cmd(uint16_t code, const uint8_t* payload, uint8_t plen) {
    if (!pos_guard_pmu_cmd_allowed(code)) return deny("read_pico_pmu_cmd", code);
    return __real_read_pico_pmu_cmd(code, payload, plen);
}

void __wrap_epd_set_vcom(uint16_t vcom) {
    if (!pos_guard_vcom_allowed(vcom)) {
        (void)deny("epd_set_vcom", vcom);
        return;
    }
    __real_epd_set_vcom(vcom);
}

esp_err_t __wrap_sy7636a_set_vcom(sy7636a_handle_t h, int mv) {
    if (!pos_guard_vcom_allowed(mv)) return deny("sy7636a_set_vcom", mv);
    return __real_sy7636a_set_vcom(h, mv);
}

esp_err_t __wrap_fca9555_set_config(fca9555_handle_t h, int port, uint8_t value) {
    if (!pos_guard_ioe_config_allowed(port, value)) {
        return deny("fca9555_set_config", ((long)port << 8) | value);
    }
    return __real_fca9555_set_config(h, port, value);
}

/* ---- once ---- */

// The board bring-up creates exactly one PMIC handle and one IO-expander handle.
// A second handle could carry a different rail configuration, or drive the same
// pins behind the board code's back, so later calls are refused.
esp_err_t __wrap_sy7636a_init(
    i2c_master_bus_handle_t bus_handle, const sy7636a_config_t* config, sy7636a_handle_t* handle
) {
    if (atomic_load(&s_sealed) || atomic_load(&s_sy_inited)) return deny("sy7636a_init", 0);
    esp_err_t err = __real_sy7636a_init(bus_handle, config, handle);
    if (err == ESP_OK) atomic_store(&s_sy_inited, true);
    return err;
}

esp_err_t __wrap_fca9555_init(
    i2c_master_bus_handle_t bus_handle, const fca9555_config_t* config, fca9555_handle_t* handle
) {
    if (atomic_load(&s_sealed) || atomic_load(&s_ioe_inited)) return deny("fca9555_init", 0);
    esp_err_t err = __real_fca9555_init(bus_handle, config, handle);
    if (err == ESP_OK) atomic_store(&s_ioe_inited, true);
    return err;
}

/* ---- sealed ---- */

i2c_master_bus_handle_t __wrap_read_pico_i2c_bus(void) {
    if (atomic_load(&s_sealed)) {
        (void)deny("read_pico_i2c_bus", 0);
        return NULL;
    }
    return __real_read_pico_i2c_bus();
}

sy7636a_handle_t __wrap_read_pico_sy7636a(void) {
    if (atomic_load(&s_sealed)) {
        (void)deny("read_pico_sy7636a", 0);
        return NULL;
    }
    return __real_read_pico_sy7636a();
}

fca9555_handle_t __wrap_read_pico_fca9555(void) {
    if (atomic_load(&s_sealed)) {
        (void)deny("read_pico_fca9555", 0);
        return NULL;
    }
    return __real_read_pico_fca9555();
}

esp_err_t __wrap_i2c_new_master_bus(
    const i2c_master_bus_config_t* bus_config, i2c_master_bus_handle_t* ret_bus_handle
) {
    if (atomic_load(&s_sealed)) return deny("i2c_new_master_bus", 0);
    return __real_i2c_new_master_bus(bus_config, ret_bus_handle);
}

esp_err_t __wrap_i2c_master_bus_add_device(
    i2c_master_bus_handle_t bus_handle, const i2c_device_config_t* dev_config,
    i2c_master_dev_handle_t* ret_handle
) {
    if (atomic_load(&s_sealed)) {
        return deny("i2c_master_bus_add_device", dev_config != NULL ? dev_config->device_address : -1);
    }
    return __real_i2c_master_bus_add_device(bus_handle, dev_config, ret_handle);
}

esp_err_t __wrap_i2c_master_get_bus_handle(
    i2c_port_num_t port_num, i2c_master_bus_handle_t* ret_handle
) {
    if (atomic_load(&s_sealed)) return deny("i2c_master_get_bus_handle", port_num);
    return __real_i2c_master_get_bus_handle(port_num, ret_handle);
}

/* ---- observe ---- */

esp_err_t __wrap_read_pico_pmu_vcom_get(int* out_mv) {
    int mv = 0;
    esp_err_t err = __real_read_pico_pmu_vcom_get(&mv);
    if (out_mv != NULL) *out_mv = (err == ESP_OK) ? mv : 0;
    // The driver already range-checks (500..2500, multiple of 10) before returning OK.
    // The first good read is latched for the rest of this boot; a later read cannot
    // replace it.
    if (err == ESP_OK && mv > 0) {
        int expected = 0;
        if (!atomic_compare_exchange_strong(&s_factory_vcom_mv, &expected, mv) && expected != mv) {
            ESP_LOGW(TAG, "PMU VCOM read %d mV differs from latched %d mV; keeping latched", mv, expected);
        }
    }
    return err;
}

/* ---- Self-test ---- */

// The comparison goes through volatile storage so the compiler cannot fold
// "address of two different functions" to false at build time.
static NOINLINE_ATTR bool same_address(const void* original, const void* wrapper) {
    const void* volatile a = original;
    const void* volatile b = wrapper;
    return a == b;
}

// Inside this object file a reference to `sym` is an undefined reference, so the
// linker points it at __wrap_sym when the wrap is in force. Taking the address
// calls nothing.
#define WRAP_CHECK(sym) \
    { #sym, (const void*)(uintptr_t)&sym, (const void*)(uintptr_t)&__wrap_##sym }

bool pos_guard_selftest(void) {
    static const struct {
        const char* name;
        const void* original;
        const void* wrapper;
    } k_wraps[] = {
        WRAP_CHECK(read_pico_pmu_vcom_set),
        WRAP_CHECK(sy7636a_set_vldo),
        WRAP_CHECK(sy7636a_set_discharge),
        WRAP_CHECK(sy7636a_set_poweron_delay),
        WRAP_CHECK(sy7636a_set_vcom_manual),
        WRAP_CHECK(read_pico_toggle_vcomctl),
        WRAP_CHECK(fca9555_set_inversion),
        WRAP_CHECK(read_pico_pmu_cmd),
        WRAP_CHECK(read_pico_pmu_vcom_get),
        WRAP_CHECK(epd_set_vcom),
        WRAP_CHECK(sy7636a_set_vcom),
        WRAP_CHECK(fca9555_set_config),
        WRAP_CHECK(sy7636a_init),
        WRAP_CHECK(fca9555_init),
        WRAP_CHECK(read_pico_i2c_bus),
        WRAP_CHECK(read_pico_sy7636a),
        WRAP_CHECK(read_pico_fca9555),
        WRAP_CHECK(i2c_new_master_bus),
        WRAP_CHECK(i2c_master_bus_add_device),
        WRAP_CHECK(i2c_master_get_bus_handle),
    };
    _Static_assert(
        sizeof(k_wraps) / sizeof(k_wraps[0]) == POS_GUARD_WRAPPED_COUNT,
        "wrap table and POS_GUARD_WRAPPED_COUNT disagree"
    );

    bool ok = true;
    for (size_t i = 0; i < sizeof(k_wraps) / sizeof(k_wraps[0]); i++) {
        if (!same_address(k_wraps[i].original, k_wraps[i].wrapper)) {
            ESP_LOGE(TAG, "selftest: %s is NOT wrapped", k_wraps[i].name);
            ok = false;
        }
    }

    // PMU command policy.
    static const uint16_t k_must_deny[] = {
        PMU_CMD_VCOM_SET,  // 0x0511, the factory VCOM write
        PMU_CMD_CONFIG_FACTORY_DEFAULT,
        PMU_CMD_BATTERY_SET_PROFILE,
        PMU_CMD_CONFIG_SET_WAKE_ON_CHARGE,
        PMU_CMD_CONFIG_SET_LOW_SOC_NOTIFY,
        PMU_CMD_CONFIG_SET_KEY_EVENTS,
        PMU_CMD_CONFIG_SET_CHARGE_LED,
        PMU_CMD_CLEAR_DIAGNOSTICS,
        PMU_CMD_RTC_RAW,
        0xFFFF,
    };
    static const uint16_t k_must_allow[] = {
        PMU_CMD_VCOM_GET,
        PMU_CMD_HOST_READY,
        PMU_CMD_HOST_REQUEST_OFF,
        PMU_CMD_SHUTDOWN_READY,
    };
    for (size_t i = 0; i < sizeof(k_must_deny) / sizeof(k_must_deny[0]); i++) {
        if (pos_guard_pmu_cmd_allowed(k_must_deny[i])) {
            ESP_LOGE(TAG, "selftest: PMU cmd 0x%04x allowed", (unsigned)k_must_deny[i]);
            ok = false;
        }
    }
    for (size_t i = 0; i < sizeof(k_must_allow) / sizeof(k_must_allow[0]); i++) {
        if (!pos_guard_pmu_cmd_allowed(k_must_allow[i])) {
            ESP_LOGE(TAG, "selftest: PMU cmd 0x%04x refused", (unsigned)k_must_allow[i]);
            ok = false;
        }
    }

    // VCOM policy. Pick probe values that are certainly neither the board default
    // nor the factory value read this boot.
    const int factory = atomic_load(&s_factory_vcom_mv);
    int probe = 1280;
    if (probe == factory) probe = 1270;
    const int must_allow = factory != 0 ? factory : POS_GUARD_BOARD_DEFAULT_VCOM_MV;
    if (!pos_guard_vcom_allowed(must_allow)) {
        ESP_LOGE(TAG, "selftest: VCOM policy refuses %d mV", must_allow);
        ok = false;
    }
    if (factory != 0 && factory != POS_GUARD_BOARD_DEFAULT_VCOM_MV
        && pos_guard_vcom_allowed(POS_GUARD_BOARD_DEFAULT_VCOM_MV)) {
        ESP_LOGE(TAG, "selftest: board default still allowed after factory VCOM was read");
        ok = false;
    }
    if (pos_guard_vcom_allowed(probe) || pos_guard_vcom_allowed(0) || pos_guard_vcom_allowed(-1)) {
        ESP_LOGE(TAG, "selftest: VCOM policy too permissive");
        ok = false;
    }

    // IO expander direction policy.
    if (!pos_guard_ioe_config_allowed(0, POS_GUARD_IOE_CFG_PORT0)
        || !pos_guard_ioe_config_allowed(0, POS_GUARD_IOE_CFG_PORT0_HOST_OFF)
        || !pos_guard_ioe_config_allowed(1, POS_GUARD_IOE_CFG_PORT1)
        || !pos_guard_ioe_config_allowed(1, POS_GUARD_IOE_CFG_PORT1_SLEEP)) {
        ESP_LOGE(TAG, "selftest: IOE policy refuses a board value");
        ok = false;
    }
    if (pos_guard_ioe_config_allowed(0, 0x00) || pos_guard_ioe_config_allowed(0, 0xFF)
        || pos_guard_ioe_config_allowed(1, POS_GUARD_IOE_CFG_PORT0)
        || pos_guard_ioe_config_allowed(2, POS_GUARD_IOE_CFG_PORT0)
        || pos_guard_ioe_config_allowed(-1, POS_GUARD_IOE_CFG_PORT1)) {
        ESP_LOGE(TAG, "selftest: IOE policy too permissive");
        ok = false;
    }

    // Real calls. Only reached when every symbol above is confirmed wrapped, and only
    // through the __wrap_ names, whose bodies never reach a driver for these inputs:
    // the deny wrappers have no __real_ reference at all, and the filter wrappers are
    // given arguments their policy refuses. No I2C traffic results.
    if (ok) {
        atomic_store(&s_selftest_running, true);
        const unsigned before = atomic_load(&s_selftest_denied);
        unsigned expected = 0;
        bool calls_ok = true;

        calls_ok &= __wrap_read_pico_pmu_vcom_set(probe) == ESP_ERR_NOT_ALLOWED;
        calls_ok &= __wrap_sy7636a_set_vldo(NULL, (sy7636a_vldo_t)0) == ESP_ERR_NOT_ALLOWED;
        calls_ok &= __wrap_sy7636a_set_discharge(NULL, 0) == ESP_ERR_NOT_ALLOWED;
        calls_ok &= __wrap_sy7636a_set_poweron_delay(NULL, 0, 0, 0, 0) == ESP_ERR_NOT_ALLOWED;
        calls_ok &= __wrap_sy7636a_set_vcom_manual(NULL, true) == ESP_ERR_NOT_ALLOWED;
        calls_ok &= __wrap_read_pico_toggle_vcomctl() == ESP_ERR_NOT_ALLOWED;
        calls_ok &= __wrap_fca9555_set_inversion(NULL, 0, 0) == ESP_ERR_NOT_ALLOWED;
        expected += 7;

        calls_ok &= __wrap_read_pico_pmu_cmd(PMU_CMD_VCOM_SET, NULL, 0) == ESP_ERR_NOT_ALLOWED;
        calls_ok &= __wrap_sy7636a_set_vcom(NULL, probe) == ESP_ERR_NOT_ALLOWED;
        calls_ok &= __wrap_fca9555_set_config(NULL, 0, 0x00) == ESP_ERR_NOT_ALLOWED;
        __wrap_epd_set_vcom((uint16_t)probe);
        expected += 4;

        if (atomic_load(&s_sealed)) {
            i2c_master_bus_handle_t bus = NULL;
            i2c_master_dev_handle_t dev = NULL;
            calls_ok &= __wrap_read_pico_i2c_bus() == NULL;
            calls_ok &= __wrap_read_pico_sy7636a() == NULL;
            calls_ok &= __wrap_read_pico_fca9555() == NULL;
            calls_ok &= __wrap_sy7636a_init(NULL, NULL, NULL) == ESP_ERR_NOT_ALLOWED;
            calls_ok &= __wrap_fca9555_init(NULL, NULL, NULL) == ESP_ERR_NOT_ALLOWED;
            calls_ok &= __wrap_i2c_new_master_bus(NULL, &bus) == ESP_ERR_NOT_ALLOWED;
            calls_ok &= __wrap_i2c_master_bus_add_device(NULL, NULL, &dev) == ESP_ERR_NOT_ALLOWED;
            calls_ok &= __wrap_i2c_master_get_bus_handle(0, &bus) == ESP_ERR_NOT_ALLOWED;
            calls_ok &= bus == NULL && dev == NULL;
            expected += 8;
        }

        const unsigned got = atomic_load(&s_selftest_denied) - before;
        atomic_store(&s_selftest_running, false);
        if (!calls_ok || got != expected) {
            ESP_LOGE(TAG, "selftest: real calls refused %u of %u", got, expected);
            ok = false;
        } else {
            ESP_LOGI(TAG, "selftest: %u real calls refused (%s)", got,
                     atomic_load(&s_sealed) ? "sealed" : "not sealed yet");
        }
    }

    return ok;
}
