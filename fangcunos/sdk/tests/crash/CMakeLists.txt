# FangCunOS test app "crash" (sdk/README.md). Output: build/crash.app.elf
cmake_minimum_required(VERSION 3.22)
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/fc_app.cmake)
project(crash)
fc_app_elf(crash)
