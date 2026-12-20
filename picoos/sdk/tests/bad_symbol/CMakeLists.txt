# PicoOS test app "badsym" (sdk/README.md). Output: build/badsym.app.elf
cmake_minimum_required(VERSION 3.22)
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/pos_app.cmake)
project(badsym)
pos_app_elf(badsym)
