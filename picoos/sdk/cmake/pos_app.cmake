# PicoOS app project template (docs/03_design/M2_实施规格.md §7).
#
# An app is a small ESP-IDF project whose top-level CMakeLists.txt is:
#
#     cmake_minimum_required(VERSION 3.22)
#     include(${CMAKE_CURRENT_LIST_DIR}/<path to>/sdk/cmake/pos_app.cmake)   # before project()
#     project(hello)
#     pos_app_elf(hello)                                                     # after project()
#
# and whose main/ component holds the app sources with PRIV_REQUIRES pos_app_stub.
# Output: build/<name>.app.elf, the file that goes to the card as app.elf
# (sdk/tools/pos_pack.py). The ordinary build/<name>.elf / .bin are by-products of
# the ESP-IDF build and are never flashed.
#
# What this sets up:
#   - ESP-IDF with only main/ and what it needs (MINIMAL_BUILD);
#   - sdk/pos_app_stub as a component (directory name = component name): it puts pos_api.h / pos_ui.h (straight from the
#     PicoOS tree, not copied) on the include path and gives the throw-away firmware
#     link bodies for them. It is not linked into the app ELF, so there the API
#     symbols stay undefined and the PicoOS loader resolves them against
#     components/pos_api/api_symbols.csv;
#   - the sdkconfig lives in the build directory, from sdk/cmake/sdkconfig.app.defaults;
#   - pos_app_elf() wraps espressif/elf_loader's project_elf(), taken from the PicoOS
#     tree's managed_components (run the PicoOS build once to get it), or from the copy
#     in the SDK release.

#
# Two layouts work: the PicoOS tree (picoos/sdk/...) and the SDK release made by
# sdk/tools/gen_sdk.py (picoos-sdk-<api>/...), which carries its own copy of
# elf_loader.cmake next to this file and the headers in include/.

get_filename_component(POS_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
get_filename_component(POS_PICOOS_DIR "${POS_SDK_DIR}/.." ABSOLUTE)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/elf_loader.cmake")
    set(POS_ELF_LOADER_CMAKE "${CMAKE_CURRENT_LIST_DIR}/elf_loader.cmake")   # SDK release
else()
    set(POS_ELF_LOADER_CMAKE "${POS_PICOOS_DIR}/managed_components/espressif__elf_loader/elf_loader.cmake")
endif()

if(NOT EXISTS "${POS_ELF_LOADER_CMAKE}")
    message(FATAL_ERROR "pos_app: ${POS_ELF_LOADER_CMAKE} is missing. Build PicoOS once "
                        "(tools/idf.ps1 build) so the component manager fetches espressif/elf_loader.")
endif()

set(EXTRA_COMPONENT_DIRS "${POS_SDK_DIR}/pos_app_stub")
set(SDKCONFIG_DEFAULTS "${POS_SDK_DIR}/cmake/sdkconfig.app.defaults")
set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Build only main and what it depends on; keeps the throw-away firmware link small.
idf_build_set_property(MINIMAL_BUILD ON)

macro(pos_app_elf app_name)
    include("${POS_ELF_LOADER_CMAKE}")
    project_elf(${app_name})
endmacro()
