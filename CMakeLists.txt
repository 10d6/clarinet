cmake_minimum_required(VERSION 3.22)
project(clarinet LANGUAGES C CXX)   # C (and OBJC/OBJCXX on macOS) for the plugin build
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

# The model is mostly one long filter, which runs about four times faster in the browser with this (docs/PLAN.md, PR 2).
# Needs Safari 16.4 or later.
set(SYNTHKIT_WASM_SIMD ON)
add_subdirectory(synthkit)
include(CTest)

synthkit_add_synth(clarinet SOURCES src/Synth.cpp src/model/Clarinet.cpp src/model/Tube.cpp src/model/Tables.cpp)

# Tests of the model on its own (native only)
if(NOT SYNTHKIT_WASM AND NOT SYNTHKIT_PLUGIN)
  add_executable(clarinet_tables_test tests/tables_test.cpp src/model/Tables.cpp)
  target_compile_features(clarinet_tables_test PRIVATE cxx_std_20)
  add_test(NAME clarinet_tables COMMAND clarinet_tables_test "${CMAKE_CURRENT_SOURCE_DIR}")
  set(MODEL src/model/Clarinet.cpp src/model/Tube.cpp src/model/Tables.cpp)
  add_executable(clarinet_model_test tests/model_test.cpp ${MODEL})
  target_compile_features(clarinet_model_test PRIVATE cxx_std_20)
  add_test(NAME clarinet_model COMMAND clarinet_model_test "${CMAKE_CURRENT_SOURCE_DIR}")
  add_executable(clarinet_play tools/play.cpp ${MODEL})      # the model on its own
  target_compile_features(clarinet_play PRIVATE cxx_std_20)
  add_executable(clarinet_even tools/even.cpp ${MODEL})      # writes src/model/Loudness.h
  target_compile_features(clarinet_even PRIVATE cxx_std_20)
  add_executable(clarinet_tune tools/tune.cpp ${MODEL})      # writes src/model/Tuning.h
  target_compile_features(clarinet_tune PRIVATE cxx_std_20)
  add_executable(clarinet_speed tools/speed.cpp ${MODEL})
  target_compile_features(clarinet_speed PRIVATE cxx_std_20)
endif()
