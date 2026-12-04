cmake_minimum_required(VERSION 3.20)
project(MelchiorHud VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Nucleo dell'HUD (OSD del visore; più avanti i modelli della stazione di terra): nessuna dipendenza da Unreal.
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../sim ${CMAKE_BINARY_DIR}/mfm EXCLUDE_FROM_ALL)

add_library(melhud STATIC src/osd.cpp)
target_include_directories(melhud PUBLIC include)
target_compile_options(melhud PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)

# Adattatore dal simulatore di volo.
add_library(melhud_sim STATIC src/sim_feed.cpp src/gcs.cpp)
target_link_libraries(melhud_sim PUBLIC melhud mfm)
target_compile_options(melhud_sim PRIVATE -Wall -Wextra -Wpedantic -Wshadow)

add_executable(melhud_tests ../stats/tests/test_main.cpp tests/test_osd.cpp tests/test_sim_osd.cpp tests/test_gcs.cpp)
target_include_directories(melhud_tests PRIVATE ../stats/tests)
target_link_libraries(melhud_tests PRIVATE melhud_sim)
target_compile_definitions(melhud_tests PRIVATE MEL_HUD_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../design/hud")
