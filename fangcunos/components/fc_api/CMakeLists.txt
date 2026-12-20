# fc_api: the app API (fc_api.h, version 1.0) and its symbol whitelist
# (docs/03_design/M2_实施规格.md §6.6; dialog and sound: M3_实施规格.md §3, §6;
# files: M5_实施规格.md §3).
#
#   include/      fc_api.h: what apps compile against (contract header)
#   include_sys/  fc_api_sys.h: resolver and mapped functions, firmware only
#   logic/        pure parts of fc_app_dialog() and of the file API (host-tested, test_host/)
#   api_symbols.csv -> fc_api_symbols.c (tools/gen_api_symbols.py; generated file
#                  is committed, tools/check_redlines.py checks it matches)
#
# fc_api.c forwards to fc_services, which in turn uses the resolver: the two
# components require each other (ESP-IDF links such cycles).
idf_component_register(
    SRCS
        "fc_api.c"
        "fc_api_dialog.c"
        "fc_api_files.c"
        "fc_api_symbols.c"
        "logic/fc_dialog_logic.c"
        "logic/fc_file_logic.c"
    INCLUDE_DIRS "include" "include_sys"
    PRIV_INCLUDE_DIRS "logic"
    REQUIRES fc_ui
    PRIV_REQUIRES fc_services esp_timer esp_hw_support freertos heap log fatfs vfs
)
