# FangCunOS app project template (docs/03_design/M2_实施规格.md §7).
#
# An app is a small ESP-IDF project whose top-level CMakeLists.txt is:
#
#     cmake_minimum_required(VERSION 3.22)
#     include(${CMAKE_CURRENT_LIST_DIR}/<path to>/sdk/cmake/fc_app.cmake)   # before project()
#     project(hello)
#     fc_app_elf(hello)                                                     # after project()
#
# and whose main/ component holds the app sources with PRIV_REQUIRES fc_app_stub.
# Output: build/<name>.app.elf, the file that goes to the card as app.elf
# (sdk/tools/fc_pack.py). The ordinary build/<name>.elf / .bin are by-products of
# the ESP-IDF build and are never flashed.
#
# What this sets up:
#   - ESP-IDF with only main/ and what it needs (MINIMAL_BUILD);
#   - sdk/fc_app_stub as a component (directory name = component name): it puts fc_api.h / fc_ui.h (straight from the
#     FangCunOS tree, not copied) on the include path and gives the throw-away firmware
#     link bodies for them. It is not linked into the app ELF, so there the API
#     symbols stay undefined and the FangCunOS loader resolves them against
#     components/fc_api/api_symbols.csv;
#   - the sdkconfig lives in the build directory, from sdk/cmake/sdkconfig.app.defaults;
#   - fc_app_elf() wraps espressif/elf_loader's project_elf(), taken from the FangCunOS
#     tree's managed_components (run the FangCunOS build once to get it), or from the copy
#     in the SDK release.

#
# Two layouts work: the FangCunOS tree (fangcunos/sdk/...) and the SDK release made by
# sdk/tools/gen_sdk.py (fangcun-sdk-<api>/...), which carries its own copy of
# elf_loader.cmake next to this file and the headers in include/.

get_filename_component(FC_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
get_filename_component(FC_FANGCUN_DIR "${FC_SDK_DIR}/.." ABSOLUTE)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/elf_loader.cmake")
    set(FC_ELF_LOADER_CMAKE "${CMAKE_CURRENT_LIST_DIR}/elf_loader.cmake")   # SDK release
else()
    set(FC_ELF_LOADER_CMAKE "${FC_FANGCUN_DIR}/managed_components/espressif__elf_loader/elf_loader.cmake")
endif()

if(NOT EXISTS "${FC_ELF_LOADER_CMAKE}")
    message(FATAL_ERROR "fc_app: ${FC_ELF_LOADER_CMAKE} is missing. Build FangCunOS once "
                        "(tools/idf.ps1 build) so the component manager fetches espressif/elf_loader.")
endif()

set(EXTRA_COMPONENT_DIRS "${FC_SDK_DIR}/fc_app_stub")
set(SDKCONFIG_DEFAULTS "${FC_SDK_DIR}/cmake/sdkconfig.app.defaults")
set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Build only main and what it depends on; keeps the throw-away firmware link small.
idf_build_set_property(MINIMAL_BUILD ON)

macro(fc_app_elf app_name)
    include("${FC_ELF_LOADER_CMAKE}")
    project_elf(${app_name})
endmacro()
