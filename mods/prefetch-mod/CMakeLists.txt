cmake_minimum_required(VERSION 3.20)
project(prefetch_mod CXX)

# 32-bit only: cmake -B build -G "Visual Studio 17 2022" -A Win32
add_library(prefetch_mod SHARED src/main.cpp)
target_include_directories(prefetch_mod PRIVATE ../../sdk/include)
set_target_properties(prefetch_mod PROPERTIES CXX_STANDARD 17)
target_compile_definitions(prefetch_mod PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
