# pos_link: the PicoLink server (M4, docs/03_design/M4_PicoLink_设计.md §4.1,
# protocol docs/03_design/M4_PicoLink_协议.md).
#
#   include/    pos_link.h (contract)
#   logic/      pure parts, host-tested (test_host/, tools/run_host_tests.py)
#
# Layering: pos_services (incl. include_sys/pos_link_sys.h), pos_api and ESP-IDF
# only. No vendored driver, no pos_hal (tools/check_redlines.py).
idf_component_register(
    SRCS
        "pos_link.c"
        "pos_link_http.c"
        "pos_link_apps.c"
        "logic/pos_link_sha256.c"
        "logic/pos_link_codec.c"
        "logic/pos_link_names.c"
        "logic/pos_link_auth.c"
        "logic/pos_link_json.c"
        "logic/pos_link_req.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "." "logic"
    REQUIRES esp_common
    PRIV_REQUIRES
        pos_services
        pos_api
        espressif__cjson
        esp_http_server
        nvs_flash
        lwip
        esp_netif
        esp_app_format
        esp_timer
        esp_hw_support
        heap
        freertos
        log
)
