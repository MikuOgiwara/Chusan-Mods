cmake_minimum_required(VERSION 3.27)
project(sdhd_patcher VERSION 0.1.0 LANGUAGES CXX)

add_library(${PROJECT_NAME} SHARED src/dllmain.cpp src/patch_table.cpp)
target_include_directories(${PROJECT_NAME} PRIVATE vendor)
set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "patcher")

add_executable(patcher-logic-test test/logic_test.cpp src/patch_table.cpp)

add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/patches.ini
        $<TARGET_FILE_DIR:${PROJECT_NAME}>/patches.ini
)
