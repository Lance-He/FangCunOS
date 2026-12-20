# FangCunOS hardware abstraction layer (L1). See include/fc_hal.h and
# docs/03_design/M1_实施规格.md §5.
#
# The only component besides fc_guard that may depend on the vendored drivers.
# Every vendored component is a PRIV_REQUIRES: no public header names a vendor type.
# logic/ holds the pure, host-tested parts (test_host/, tools/run_host_tests.py).
idf_component_register(
    SRCS
        "fc_hal_board.c"
        "fc_hal_display.c"
        "fc_hal_touch.c"
        "fc_hal_power.c"
        "fc_hal_storage.c"
        "fc_hal_imu.c"
        "fc_hal_buzzer.c"
        "fc_hal_led.c"
        "fc_hal_rtc.c"
        "fc_hal_diag.c"
        "logic/fc_hal_keymap.c"
        "logic/fc_hal_refresh.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "." "logic"
    PRIV_REQUIRES
        fc_guard
        read_pico
        read_pico_pmu
        epdiy
        e0470_epaper_waveform
        cst836u
        sc7a20h
        esp_driver_gpio
        esp_hw_support
        esp_timer
        esp_system
        freertos
        log
)
