# PicoOS test app "hang" (sdk/README.md). Output: build/hang.app.elf
cmake_minimum_required(VERSION 3.22)
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/pos_app.cmake)
project(hang)
pos_app_elf(hang)
