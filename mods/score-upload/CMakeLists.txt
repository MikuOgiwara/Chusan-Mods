cmake_minimum_required(VERSION 3.20)
project(score_upload CXX)

# The game is 32-bit: configure with -A Win32, e.g.
#   cmake -B build -G "Visual Studio 17 2022" -A Win32
#   cmake --build build --config Release
# then copy build/Release/score_upload.dll into the game's mods\ folder.

add_library(score_upload SHARED src/main.cpp)
target_include_directories(score_upload PRIVATE ../../sdk/include)
set_target_properties(score_upload PROPERTIES CXX_STANDARD 17)
