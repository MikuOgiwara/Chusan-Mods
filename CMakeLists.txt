# Builds every mod: cmake -B build -A Win32, then cmake --build build --config Release
cmake_minimum_required(VERSION 3.20)
project(chusan_mods CXX)

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sdk/include/chusan/modapi.h")
    message(FATAL_ERROR "The sdk folder is empty. Run: git submodule update --init")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "The game is 32-bit: configure a new folder with -A Win32")
endif()

file(GLOB MODS "${CMAKE_CURRENT_SOURCE_DIR}/mods/*/CMakeLists.txt")
foreach(file ${MODS})
    get_filename_component(folder "${file}" DIRECTORY)
    get_filename_component(name "${folder}" NAME)
    add_subdirectory("${folder}" "mods/${name}")
endforeach()
