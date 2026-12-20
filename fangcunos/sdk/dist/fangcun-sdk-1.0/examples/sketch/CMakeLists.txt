# FangCunOS example app "sketch" (sdk/README.md). Output: build/sketch.app.elf
cmake_minimum_required(VERSION 3.22)
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/fc_app.cmake)
project(sketch)
fc_app_elf(sketch)
