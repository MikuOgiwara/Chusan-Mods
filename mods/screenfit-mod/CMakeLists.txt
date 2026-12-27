cmake_minimum_required(VERSION 3.20)
project(screenfit_mod CXX)

# 32-bit only: cmake -B build -G "Visual Studio 17 2022" -A Win32
# then: cmake --build build --config Release
# and copy build/Release/screenfit_mod.dll into the game's mods\ folder.

add_library(screenfit_mod SHARED src/main.cpp)
target_include_directories(screenfit_mod PRIVATE ../../sdk/include src)
set_target_properties(screenfit_mod PROPERTIES CXX_STANDARD 17)
target_compile_definitions(screenfit_mod PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_link_libraries(screenfit_mod PRIVATE user32)

add_executable(screenfit_fit_test tests/fit_test.cpp)
target_include_directories(screenfit_fit_test PRIVATE ../../sdk/include src tests)
set_target_properties(screenfit_fit_test PROPERTIES CXX_STANDARD 17)
