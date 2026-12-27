cmake_minimum_required(VERSION 3.20)
project(betterrandom_mod CXX)

# 32-bit only: cmake -B build -G "Visual Studio 17 2022" -A Win32
# then: cmake --build build --config Release
# and copy build/Release/betterrandom_mod.dll into the game's mods\ folder.

add_library(betterrandom_mod SHARED src/main.cpp src/skin.cpp)
target_include_directories(betterrandom_mod PRIVATE ../../sdk/include src)
set_target_properties(betterrandom_mod PROPERTIES CXX_STANDARD 17)
target_compile_definitions(betterrandom_mod PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

add_executable(betterrandom_sites_test tests/sites_test.cpp)
target_include_directories(betterrandom_sites_test PRIVATE src tests)
set_target_properties(betterrandom_sites_test PROPERTIES CXX_STANDARD 17)

add_executable(betterrandom_layout_test tests/layout_test.cpp)
target_include_directories(betterrandom_layout_test PRIVATE src tests)
set_target_properties(betterrandom_layout_test PROPERTIES CXX_STANDARD 17)
target_compile_definitions(betterrandom_layout_test PRIVATE _CRT_SECURE_NO_WARNINGS)
