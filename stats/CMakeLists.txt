cmake_minimum_required(VERSION 3.20)
project(MelchiorStats VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Statistiche e achievements della piattaforma interna: nessuna dipendenza esterna, nessuna dipendenza da Unreal.
add_library(melstats STATIC src/csv.cpp src/catalog.cpp src/engine.cpp src/profile.cpp)
target_include_directories(melstats PUBLIC include)
target_compile_options(melstats PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)

add_executable(melstats_tests tests/test_main.cpp tests/test_catalog.cpp tests/test_engine.cpp tests/test_profile.cpp)
target_link_libraries(melstats_tests PRIVATE melstats)
target_compile_definitions(melstats_tests PRIVATE MEL_CATALOG_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../design/achievements")
