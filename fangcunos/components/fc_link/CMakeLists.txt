# fc_link: the FCLink server (M4, docs/03_design/M4_FCLink_设计.md §4.1,
# protocol docs/03_design/M4_FCLink_协议.md).
#
#   include/    fc_link.h (contract)
#   logic/      pure parts, host-tested (test_host/, tools/run_host_tests.py)
#
# Layering: fc_services (incl. include_sys/fc_link_sys.h), fc_api and ESP-IDF
# only. No vendored driver, no fc_hal (tools/check_redlines.py).
idf_component_register(
    SRCS
        "fc_link.c"
        "fc_link_http.c"
        "fc_link_apps.c"
        "logic/fc_link_sha256.c"
        "logic/fc_link_codec.c"
        "logic/fc_link_names.c"
        "logic/fc_link_auth.c"
        "logic/fc_link_json.c"
        "logic/fc_link_req.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "." "logic"
    REQUIRES esp_common
    PRIV_REQUIRES
        fc_services
        fc_api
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
