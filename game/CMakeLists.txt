# Cross-platform build of FIFA 14: Recompiled (ReXGlue project)
# Supports Android ARM64 (libfifa14.so), macOS (ARM64/x64), and Windows (x64/ARM64).

cmake_minimum_required(VERSION 3.25)

if(ANDROID)
    project(fifa14 LANGUAGES CXX)
else()
    project(fifa14 LANGUAGES CXX)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
    add_compile_options(-march=x86-64-v2)
endif()

include(generated/rexglue.cmake)

set(FIXES ${CMAKE_CURRENT_SOURCE_DIR}/fixes)
set(FIFA14_SOURCES
    src/main.cpp
    src/data_folder.cpp
    src/fps_counter.cpp
    src/quit_shortcut.cpp
    src/frame_rate.cpp
    src/launcher_redirect.cpp
    src/game_window.cpp
    src/thread_stats.cpp
    src/touch_input.cpp
    ${FIXES}/kernel_stubs.cpp
    ${FIXES}/gpu_memcpy.cpp
    ${FIXES}/present_interval.cpp
    ${FIXES}/ring_wait_sleep.cpp
    ${FIXES}/boot_race_fixes.cpp
    ${FIXES}/ui_object_watch.cpp
)

if(WIN32)
    add_executable(fifa14 WIN32 ${FIFA14_SOURCES})
    target_link_libraries(fifa14 PRIVATE comctl32)
elseif(ANDROID)
    add_library(fifa14 SHARED ${FIFA14_SOURCES})
else()
    add_executable(fifa14 ${FIFA14_SOURCES})
endif()

rexglue_setup_target(fifa14 GPU_PLUGINS xenos)
