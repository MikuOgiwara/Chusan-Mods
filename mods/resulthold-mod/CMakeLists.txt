cmake_minimum_required(VERSION 3.20)
project(resulthold_mod CXX)

# 32-bit only: cmake -B build -G "Visual Studio 17 2022" -A Win32
# then: cmake --build build --config Release
# and copy build/Release/resulthold_mod.dll into the game's mods\ folder.

add_library(resulthold_mod SHARED src/main.cpp)
target_include_directories(resulthold_mod PRIVATE ../../sdk/include src)
set_target_properties(resulthold_mod PROPERTIES CXX_STANDARD 17)
target_compile_definitions(resulthold_mod PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

add_executable(resulthold_sites_test tests/sites_test.cpp)
target_include_directories(resulthold_sites_test PRIVATE ../../sdk/include src tests)
set_target_properties(resulthold_sites_test PROPERTIES CXX_STANDARD 17)
