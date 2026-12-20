# FangCunOS example app "hello" (sdk/README.md). Output: build/hello.app.elf
cmake_minimum_required(VERSION 3.22)
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/fc_app.cmake)
project(hello)
fc_app_elf(hello)
