cmake_minimum_required(VERSION 3.16)
project(firemonitor C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

find_path(RAYLIB_INCLUDE_DIR NAMES raylib.h
          HINTS /opt/homebrew/include /usr/local/include)
find_library(RAYLIB_LIBRARY NAMES raylib
             HINTS /opt/homebrew/lib /usr/local/lib)

if(NOT RAYLIB_INCLUDE_DIR OR NOT RAYLIB_LIBRARY)
  message(FATAL_ERROR "raylib not found - install it with: brew install raylib")
endif()

# core/, gfx/ and ui/ are platform independent and carry no raylib dependency:
# they are reused verbatim by the ESP32 build. Only platform/desktop uses raylib.
add_executable(firemonitor
  src/core/temp_filter.c
  src/core/rate_est.c
  src/core/history.c
  src/core/zone.c
  src/core/engine.c
  src/core/idle.c
  src/core/tap.c
  src/core/alarm.c
  src/core/blank.c
  src/gfx/gfx.c
  src/gfx/font.c
  src/ui/dashboard.c
  src/ui/flame.c
  src/ui/gauge.c
  src/platform/desktop/power.c
  src/platform/desktop/touch.c
  src/platform/desktop/audio.c
  src/platform/desktop/sensor_sweep.c
  src/platform/desktop/profile.c
  src/platform/desktop/shot.c
  src/platform/desktop/selftest.c
  src/platform/desktop/main.c
)

target_include_directories(firemonitor PRIVATE src ${RAYLIB_INCLUDE_DIR})
target_compile_options(firemonitor PRIVATE -Wall -Wextra)
target_link_libraries(firemonitor PRIVATE ${RAYLIB_LIBRARY})

add_custom_target(shots
  COMMAND $<TARGET_FILE:firemonitor> --shots-all ${CMAKE_SOURCE_DIR}/shots
  DEPENDS firemonitor
  COMMENT "Rendering the screenshot matrix into shots/"
  VERBATIM)
