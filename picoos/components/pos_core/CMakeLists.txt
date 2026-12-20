# PicoOS kernel primitives (L2). See docs/03_design/M1_实施规格.md §6.
#
# Only src/port_freertos.c may include ESP-IDF / FreeRTOS headers. The host back
# end (src/port_host.c) and test_host/host_main.c are for tools/run_host_tests.py
# and never go into the firmware. The test sources under test_host/ do: they are
# what pos_core_selftest() runs on the device.
idf_component_register(
    SRCS
        "src/port_freertos.c"
        "src/pos_status.c"
        "src/pos_log.c"
        "src/pos_mutex.c"
        "src/pos_thread.c"
        "src/pos_mq.c"
        "src/pos_pubsub.c"
        "src/pos_record.c"
        "src/pos_timer.c"
        "src/pos_check.c"
        "pos_core_selftest.c"
        "test_host/suites.c"
        "test_host/pos_status_test.c"
        "test_host/pos_mutex_test.c"
        "test_host/pos_thread_test.c"
        "test_host/pos_mq_test.c"
        "test_host/pos_pubsub_test.c"
        "test_host/pos_record_test.c"
        "test_host/pos_timer_test.c"
        "test_host/pos_check_test.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "src" "test_host"
    REQUIRES pos_test
    PRIV_REQUIRES freertos esp_system esp_timer log esp_common
)
