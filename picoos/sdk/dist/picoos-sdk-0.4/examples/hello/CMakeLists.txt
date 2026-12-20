# PicoOS example app "hello" (sdk/README.md). Output: build/hello.app.elf
cmake_minimum_required(VERSION 3.22)
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/pos_app.cmake)
project(hello)
pos_app_elf(hello)
