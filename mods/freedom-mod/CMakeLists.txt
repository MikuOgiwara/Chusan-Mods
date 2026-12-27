cmake_minimum_required(VERSION 3.20)
project(freedom_mod CXX)

# 32-bit only: cmake -B build -G "Visual Studio 17 2022" -A Win32
# then: cmake --build build --config Release
# and copy build/Release/freedom_mod.dll into the game's mods\ folder.

add_library(freedom_mod SHARED src/main.cpp src/freedom.cpp src/credit.cpp src/trigger.cpp src/tracknum.cpp)
target_include_directories(freedom_mod PRIVATE ../../sdk/include src)
set_target_properties(freedom_mod PROPERTIES CXX_STANDARD 17)
target_compile_definitions(freedom_mod PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

add_executable(freedom_logic_test tests/logic_test.cpp)
target_include_directories(freedom_logic_test PRIVATE src)
set_target_properties(freedom_logic_test PROPERTIES CXX_STANDARD 17)

add_executable(freedom_derive_test tests/derive_test.cpp)
target_include_directories(freedom_derive_test PRIVATE src tests)
set_target_properties(freedom_derive_test PROPERTIES CXX_STANDARD 17)
