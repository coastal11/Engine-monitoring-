# ESP-IDF project for the Waveshare ESP32-S3-Touch-LCD-4.3B (800x480, CAN on GPIO15/16).
cmake_minimum_required(VERSION 3.16)

set(EDM_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)
set(EXTRA_COMPONENT_DIRS
    ${EDM_ROOT}/third_party/lvgl
    ${CMAKE_CURRENT_LIST_DIR}/components)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(engine_data_monitor)
