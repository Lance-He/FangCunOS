# FangCunOS M0 spike 1: the program loaded by espressif/elf_loader.
# See docs/03_design/M0_实施规格.md §7.1 and README.md here.
#
# Output: build/hello.app.elf (produced by project_elf()).
cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Build only main and what it depends on; keeps the throw-away firmware link small.
idf_build_set_property(MINIMAL_BUILD ON)
project(hello)

# elf_loader README: include(elf_loader) + project_elf(<name>) after project().
include(elf_loader)
project_elf(hello)
