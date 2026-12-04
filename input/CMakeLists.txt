cmake_minimum_required(VERSION 3.20)
project(MelchiorInput VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Comandi di volo: nucleo indipendente dal sistema di input (in Unreal i dati grezzi arrivano da SDL3).
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../sim ${CMAKE_BINARY_DIR}/mfm EXCLUDE_FROM_ALL)

add_library(melinput STATIC src/input.cpp)
target_include_directories(melinput PUBLIC include)
target_compile_options(melinput PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)

add_library(melinput_flight STATIC src/flight_bridge.cpp)
target_link_libraries(melinput_flight PUBLIC melinput mfm)

add_executable(melinput_tests ../stats/tests/test_main.cpp tests/test_input.cpp)
target_include_directories(melinput_tests PRIVATE ../stats/tests)
target_link_libraries(melinput_tests PRIVATE melinput_flight)
