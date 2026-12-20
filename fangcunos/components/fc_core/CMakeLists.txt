# FangCunOS kernel primitives (L2). See docs/03_design/M1_实施规格.md §6.
#
# Only src/port_freertos.c may include ESP-IDF / FreeRTOS headers. The host back
# end (src/port_host.c) and test_host/host_main.c are for tools/run_host_tests.py
# and never go into the firmware. The test sources under test_host/ do: they are
# what fc_core_selftest() runs on the device.
idf_component_register(
    SRCS
        "src/port_freertos.c"
        "src/fc_status.c"
        "src/fc_log.c"
        "src/fc_mutex.c"
        "src/fc_thread.c"
        "src/fc_mq.c"
        "src/fc_pubsub.c"
        "src/fc_record.c"
        "src/fc_timer.c"
        "src/fc_check.c"
        "fc_core_selftest.c"
        "test_host/suites.c"
        "test_host/fc_status_test.c"
        "test_host/fc_mutex_test.c"
        "test_host/fc_thread_test.c"
        "test_host/fc_mq_test.c"
        "test_host/fc_pubsub_test.c"
        "test_host/fc_record_test.c"
        "test_host/fc_timer_test.c"
        "test_host/fc_check_test.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "src" "test_host"
    REQUIRES fc_test
    PRIV_REQUIRES freertos esp_system esp_timer log esp_common
)
