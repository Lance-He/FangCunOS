# FangCunOS test app "hang" (sdk/README.md). Output: build/hang.app.elf
cmake_minimum_required(VERSION 3.22)
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/fc_app.cmake)
project(hang)
fc_app_elf(hang)
