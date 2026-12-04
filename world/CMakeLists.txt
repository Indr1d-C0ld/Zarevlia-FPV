cmake_minimum_required(VERSION 3.20)
project(MelchiorWorld VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Nucleo del mondo (design/08): tempo, meteo, rete, villaggi, logistica, salvataggio. Nessuna dipendenza esterna,
# nessuna dipendenza da Unreal. Ogni modulo è src/<modulo>.cpp con le prove in tests/test_<modulo>.cpp.
# -DMELWORLD_MODULES="calendar;weather" compila solo alcuni moduli (sviluppo in parallelo).
set(MELWORLD_MODULES "calendar;weather;network;settlements;logistics;front;factions;electronic;tasks;world;near;hit;missions" CACHE STRING "Moduli da compilare")

set(SOURCES "")
set(TESTS tests/test_main.cpp)
foreach(m ${MELWORLD_MODULES})
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/${m}.cpp)
    list(APPEND SOURCES src/${m}.cpp)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_${m}.cpp)
      list(APPEND TESTS tests/test_${m}.cpp)
    endif()
  endif()
endforeach()

add_library(melworld STATIC ${SOURCES})
target_include_directories(melworld PUBLIC include)
target_compile_options(melworld PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)

add_executable(melworld_tests ${TESTS})
target_link_libraries(melworld_tests PRIVATE melworld)
target_compile_definitions(melworld_tests PRIVATE MEL_WORLD_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")

if("world" IN_LIST MELWORLD_MODULES AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tools/mel_world.cpp)
  add_executable(mel_world tools/mel_world.cpp)
  target_link_libraries(mel_world PRIVATE melworld)
endif()
