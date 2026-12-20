# FangCunOS start-up. See docs/03_design/M2_实施规格.md §9.
# The project uses MINIMAL_BUILD, so every component used here is listed.
# main/ sees the hardware only through fc_hal: no vendored driver component and no
# safety gate here (tools/check_redlines.py, check 9).
#
# CONFIG_FANGCUN_BOOT_M1_TESTS (Kconfig.projbuild) builds the M1 test firmware of
# docs/03_design/M1_实施规格.md §8 instead of the desktop; only then are m1/ and
# fc_test part of the image.

set(srcs "app_main.c" "boot_power_only.c")
# M4: fc_link (FCLink server, started after the runtime).
set(requires fc_hal fc_core fc_services fc_link desktop esp_timer esp_system log freertos)
set(includes ".")
if(CONFIG_FANGCUN_BOOT_M1_TESTS)
    list(APPEND srcs
        "m1/m1_boot.c"
        "m1/m1_auto.c"
        "m1/m1_common.c"
        "m1/m1_stress.c"
        "m1/m1_text.c"
        "m1/m1_ui.c")
    list(APPEND requires fc_test heap)
    list(APPEND includes "m1")
endif()

idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS ${includes}
    REQUIRES ${requires}
)
