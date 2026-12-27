cmake_minimum_required(VERSION 3.20)
project(headphone_audio CXX)

# The game is 32-bit: configure with -A Win32, e.g.
#   cmake -B build -G "Visual Studio 17 2022" -A Win32
#   cmake --build build --config Release
# then copy build/Release/headphone_audio.dll into the game's mods\ folder.

add_library(headphone_audio SHARED src/main.cpp)
target_include_directories(headphone_audio PRIVATE ../../sdk/include)
set_target_properties(headphone_audio PROPERTIES CXX_STANDARD 17)
