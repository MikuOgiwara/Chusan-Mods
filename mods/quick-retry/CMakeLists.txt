cmake_minimum_required(VERSION 3.20)
project(quick_retry CXX)

# The game is 32-bit: configure with -A Win32, e.g.
#   cmake -B build -G "Visual Studio 17 2022" -A Win32
#   cmake --build build --config Release
# then copy build/Release/quick_retry.dll into the game's mods\ folder.
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR
        "quick_retry must be built 32-bit. Re-configure with -A Win32.")
endif()

set(CHUSAN_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk"
    CACHE PATH "Path to the mod SDK (the folder containing include/chusan)")

if(NOT EXISTS "${CHUSAN_SDK}/include/chusan/modapi.h")
    message(FATAL_ERROR
        "mod SDK not found at '${CHUSAN_SDK}'.\n"
        "Re-configure with -DCHUSAN_SDK=<path to the sdk folder>.")
endif()

add_library(quick_retry SHARED
    src/main.cpp
    src/aime_probe.cpp
    src/card_reader.cpp
    src/config.cpp
    src/log.cpp
    src/retry.cpp
    src/segatools.cpp
    src/slider.cpp
    src/sm.cpp
    src/trigger.cpp
)

target_include_directories(quick_retry PRIVATE "${CHUSAN_SDK}/include")
set_target_properties(quick_retry PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)

if(MSVC)
    target_compile_options(quick_retry PRIVATE /W4)
    target_compile_definitions(quick_retry PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()
