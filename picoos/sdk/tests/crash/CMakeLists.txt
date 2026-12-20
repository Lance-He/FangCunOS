# PicoOS test app "crash" (sdk/README.md). Output: build/crash.app.elf
cmake_minimum_required(VERSION 3.22)
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/pos_app.cmake)
project(crash)
pos_app_elf(crash)
