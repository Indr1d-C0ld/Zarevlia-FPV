cmake_minimum_required(VERSION 3.20)
project(MelchiorFlightModel VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Nucleo di simulazione: nessuna dipendenza esterna, nessuna dipendenza da Unreal.
add_library(mfm STATIC
  src/rigid_body.cpp
  src/obstacles.cpp
  src/motor.cpp
  src/propeller.cpp
  src/rotor.cpp
  src/wind.cpp
  src/sensors.cpp
  src/estimator.cpp
  src/damage.cpp
  src/radio.cpp
  src/radio_path.cpp src/ew.cpp src/relay.cpp src/fiber.cpp
  src/battery.cpp
  src/aero.cpp
  src/rates.cpp
  src/pid.cpp
  src/mixer.cpp
  src/flight_controller.cpp
  src/drone.cpp
  src/presets.cpp
  src/blackbox.cpp
)
target_include_directories(mfm PUBLIC include)
target_compile_options(mfm PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)

add_executable(mfm_tests tests/test_main.cpp tests/test_core.cpp tests/test_flight.cpp tests/test_modes.cpp tests/test_aero.cpp tests/test_thermal.cpp tests/test_sensors.cpp tests/test_damage.cpp tests/test_radio.cpp tests/test_radio_path.cpp tests/test_ew.cpp tests/test_relay.cpp tests/test_fiber.cpp tests/test_obstacles.cpp)
target_link_libraries(mfm_tests PRIVATE mfm)

add_executable(mfm_bench tools/bench.cpp)
target_link_libraries(mfm_bench PRIVATE mfm)

enable_testing()
add_test(NAME mfm_tests COMMAND mfm_tests)

add_executable(mfm_radio tools/radio_ranges.cpp)
target_link_libraries(mfm_radio PRIVATE mfm)
