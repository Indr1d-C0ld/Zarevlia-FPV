cmake_minimum_required(VERSION 3.20)
project(MelchiorAudio VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Audio sintetizzato: nucleo indipendente dal motore di gioco (in Unreal lo suona un componente di sintesi).
add_library(melaudio STATIC src/audio.cpp)
target_include_directories(melaudio PUBLIC include)
target_compile_options(melaudio PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)

add_executable(melaudio_tests ../stats/tests/test_main.cpp tests/test_audio.cpp)
target_include_directories(melaudio_tests PRIVATE ../stats/tests)
target_link_libraries(melaudio_tests PRIVATE melaudio)

# Scrive un file WAV di prova da ascoltare: accensione, armamento, decollo, volo, urto, avvisi.
add_executable(melaudio_demo tools/demo.cpp)
target_link_libraries(melaudio_demo PRIVATE melaudio)
