# PicoOS hardware abstraction layer (L1). See include/pos_hal.h and
# docs/03_design/M1_实施规格.md §5.
#
# The only component besides pos_guard that may depend on the vendored drivers.
# Every vendored component is a PRIV_REQUIRES: no public header names a vendor type.
# logic/ holds the pure, host-tested parts (test_host/, tools/run_host_tests.py).
idf_component_register(
    SRCS
        "pos_hal_board.c"
        "pos_hal_display.c"
        "pos_hal_touch.c"
        "pos_hal_power.c"
        "pos_hal_storage.c"
        "pos_hal_imu.c"
        "pos_hal_buzzer.c"
        "pos_hal_led.c"
        "pos_hal_rtc.c"
        "logic/pos_hal_keymap.c"
        "logic/pos_hal_refresh.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "." "logic"
    PRIV_REQUIRES
        pos_guard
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
