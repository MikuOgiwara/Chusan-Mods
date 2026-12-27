cmake_minimum_required(VERSION 3.20)
project(leveldecimal_mod CXX)

# 32-bit only: cmake -B build -G "Visual Studio 17 2022" -A Win32
# then: cmake --build build --config Release
# and copy build/Release/leveldecimal_mod.dll into the game's mods\ folder.

add_library(leveldecimal_mod SHARED src/main.cpp)
target_include_directories(leveldecimal_mod PRIVATE ../../sdk/include src)
set_target_properties(leveldecimal_mod PROPERTIES CXX_STANDARD 17)
target_compile_definitions(leveldecimal_mod PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

add_executable(leveldecimal_sites_test tests/sites_test.cpp)
target_include_directories(leveldecimal_sites_test PRIVATE src tests)
set_target_properties(leveldecimal_sites_test PROPERTIES CXX_STANDARD 17)
