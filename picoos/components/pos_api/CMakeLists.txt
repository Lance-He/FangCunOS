# pos_api: the app API (pos_api.h, version 0.4) and its symbol whitelist
# (docs/03_design/M2_实施规格.md §6.6; dialog and sound: M3_实施规格.md §3, §6;
# files: M5_实施规格.md §3).
#
#   include/      pos_api.h: what apps compile against (contract header)
#   include_sys/  pos_api_sys.h: resolver and mapped functions, firmware only
#   logic/        pure parts of pos_app_dialog() and of the file API (host-tested, test_host/)
#   api_symbols.csv -> pos_api_symbols.c (tools/gen_api_symbols.py; generated file
#                  is committed, tools/check_redlines.py checks it matches)
#
# pos_api.c forwards to pos_services, which in turn uses the resolver: the two
# components require each other (ESP-IDF links such cycles).
idf_component_register(
    SRCS
        "pos_api.c"
        "pos_api_dialog.c"
        "pos_api_files.c"
        "pos_api_symbols.c"
        "logic/pos_dialog_logic.c"
        "logic/pos_file_logic.c"
    INCLUDE_DIRS "include" "include_sys"
    PRIV_INCLUDE_DIRS "logic"
    REQUIRES pos_ui
    PRIV_REQUIRES pos_services esp_timer esp_hw_support freertos heap log fatfs vfs
)
