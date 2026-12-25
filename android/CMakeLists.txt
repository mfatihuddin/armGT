cmake_minimum_required(VERSION 3.24)

project(armgt_android LANGUAGES CXX)

if(NOT ANDROID)
    message(FATAL_ERROR "Configure this directory with the Android NDK toolchain.")
endif()

if(NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "armGT Android currently supports arm64-v8a only; got ${ANDROID_ABI}.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(armgt_android SHARED
    src/main/cpp/native_bridge.cpp
    ../daemon/src/guest_memory_map.cpp
    ../daemon/src/renderer_bridge.cpp
    ../daemon/src/timeline_trace.cpp
)

target_include_directories(armgt_android PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../daemon/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../protocol/include"
)

target_compile_definitions(armgt_android PRIVATE
    ARMGT_ANDROID=1
    ARMGT_MIN_SDK=33
)

target_compile_options(armgt_android PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Wno-unused-parameter
)

find_library(ANDROID_LOG_LIB log REQUIRED)
find_library(ANDROID_LIB android REQUIRED)
target_link_libraries(armgt_android PRIVATE
    ${ANDROID_LOG_LIB}
    ${ANDROID_LIB}
)

# Android 15+ devices may use 16 KiB memory pages. Keep every PT_LOAD
# segment compatible with 16 KiB while preserving Android 13 API support.
target_link_options(armgt_android PRIVATE
    "-Wl,-z,max-page-size=16384"
    "-Wl,-z,common-page-size=16384"
)

set_target_properties(armgt_android PROPERTIES
    OUTPUT_NAME "armgt_android"
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)
