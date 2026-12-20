# FangCunOS built-in desktop and boot screen. See include/desktop.h and
# docs/03_design/M2_实施规格.md §8.
#
# Uses fc_ui, fc_services, fc_api and fc_core only; never fc_hal or a vendored
# driver (tools/check_redlines.py, check 10). logic/ holds the pure, host-tested
# parts (test_host/, tools/run_host_tests.py).
idf_component_register(
    SRCS
        "boot_screen.c"
        "desktop.c"
        "desktop_menu.c"
        "desktop_draw.c"
        "desktop_frame.c"
        "desktop_settings.c"
        "desktop_sys.c"
        "desktop_net.c"
        "desktop_time.c"
        "desktop_link.c"
        "logic/desktop_logic.c"
        "logic/dl_format.c"
        "logic/dl_keyboard.c"
        "logic/dl_time.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "." "logic"
    PRIV_REQUIRES
        fc_ui
        fc_services
        fc_api
        fc_core
        fc_link    # M4: fc_link_status / fc_link_unpair_all for the "电脑连接" page
)
