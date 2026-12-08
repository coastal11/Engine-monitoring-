# Host (PC) build: core library, unit tests and the desktop simulator.
# The ESP32 firmware is a separate ESP-IDF project in firmware/.
cmake_minimum_required(VERSION 3.16)
project(engine_data_monitor CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(EDM_BUILD_SIM "Build the LVGL desktop simulator (needs LVGL source)" ON)
set(LVGL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lvgl" CACHE PATH "Path to LVGL v9 source")

add_library(edm_core STATIC
  core/src/engine_data.cpp
  core/src/decoder.cpp
  core/src/fault_text.cpp
  core/src/alarms.cpp
  core/src/simulator.cpp)
target_include_directories(edm_core PUBLIC core/include)
target_compile_options(edm_core PRIVATE -Wall -Wextra)

if(EMSCRIPTEN)
  # Browser demo: emcmake cmake -S . -B build/web && cmake --build build/web
  file(GLOB_RECURSE LVGL_SOURCES "${LVGL_DIR}/src/*.c")
  add_library(lvgl STATIC ${LVGL_SOURCES})
  target_include_directories(lvgl PUBLIC "${LVGL_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/sim")
  target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE)
  add_executable(edm_web sim/web_main.cpp ui/ui.cpp)
  target_include_directories(edm_web PRIVATE ui)
  target_link_libraries(edm_web edm_core lvgl)
  set_target_properties(edm_web PROPERTIES SUFFIX ".js" LINK_FLAGS
    "-O2 -sWASM=0 -sSINGLE_FILE=1 -sMODULARIZE=1 -sEXPORT_NAME=EdmModule -sENVIRONMENT=web -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=33554432 -sEXPORTED_FUNCTIONS=['_edm_init','_edm_restart','_edm_step','_edm_pointer','_edm_frame','_edm_cycle_seconds'] -sEXPORTED_RUNTIME_METHODS=['HEAPU8']")
  return()
endif()

enable_testing()
add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core edm_core)
add_test(NAME core COMMAND test_core)

if(EDM_BUILD_SIM)
  if(NOT EXISTS "${LVGL_DIR}/lvgl.h")
    message(FATAL_ERROR "LVGL not found at ${LVGL_DIR}. Run: git clone --depth 1 -b v9.2.2 https://github.com/lvgl/lvgl.git third_party/lvgl  (or configure with -DEDM_BUILD_SIM=OFF)")
  endif()
  find_package(PkgConfig)
  if(PkgConfig_FOUND)
    pkg_check_modules(SDL2 sdl2)
  endif()

  file(GLOB_RECURSE LVGL_SOURCES "${LVGL_DIR}/src/*.c")
  add_library(lvgl STATIC ${LVGL_SOURCES})
  target_include_directories(lvgl PUBLIC "${LVGL_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/sim")
  target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE)
  if(SDL2_FOUND)
    target_compile_definitions(lvgl PUBLIC EDM_HAVE_SDL=1)
    target_include_directories(lvgl PUBLIC ${SDL2_INCLUDE_DIRS})
    target_link_libraries(lvgl PUBLIC ${SDL2_LIBRARIES})
  endif()

  add_executable(edm_sim sim/main.cpp ui/ui.cpp)
  target_include_directories(edm_sim PRIVATE ui)
  target_link_libraries(edm_sim edm_core lvgl m)
endif()
