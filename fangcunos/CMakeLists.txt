# FangCunOS — see docs/03_design/FangCunOS_技术方案.md and M0_实施规格.md
cmake_minimum_required(VERSION 3.22)

# Official drivers live verbatim under components/vendor (see tools/vendor_sync.py).
# Built-in apps (the desktop) live under apps_builtin (M2 spec §9).
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/components/vendor"
    "${CMAKE_CURRENT_LIST_DIR}/apps_builtin")

# The one version number: esp_app_desc_t.version, shown in 系统信息 and FCLink,
# and read from an OTA image header by the PC (M4). Bump it per release.
set(PROJECT_VER "0.5.0")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Build only main and what it depends on.
idf_build_set_property(MINIMAL_BUILD ON)
project(fangcunos)
