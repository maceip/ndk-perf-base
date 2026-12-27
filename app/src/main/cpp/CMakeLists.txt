cmake_minimum_required(VERSION 3.22.1)
project("NDK App Template" VERSION 1.0.0 LANGUAGES C CXX)

set(CLANG_TIDY_PATH
  "${ANDROID_TOOLCHAIN_ROOT}/bin/clang-tidy${ANDROID_TOOLCHAIN_SUFFIX}")
set(CMAKE_CXX_CLANG_TIDY ${CLANG_TIDY_PATH} "-checks=android-*")

# Link-time optimization only happens if the objects are compiled for it too, so
# this has to be both a compile and a link option. Debug builds skip it to stay
# fast to build and easy to step through.
add_compile_options($<$<NOT:$<CONFIG:Debug>>:-flto>)
add_link_options($<$<NOT:$<CONFIG:Debug>>:-flto>)

# The library sources are compiled as an OBJECT library rather than as a SHARED
# library to avoid ODR issues with libc++_static when linking the tests. This is
# similar to repackaging a static library as a shared library, but is the CMake
# way of doing it, and doesn't waste time building the intermediate static
# library.
add_library(app_impl OBJECT
  app.cpp
  digit_canvas.cpp
  digit_image.cpp
  digit_network.cpp
  matmul.cpp
  matmul_sme2.cpp
  renderer.cpp
)
target_include_directories(app_impl PUBLIC include)
target_compile_features(app_impl PUBLIC cxx_std_20)
target_compile_options(app_impl
  PRIVATE
    -Wall
    -Wextra
    -Werror
    # Vulkan's structs have a lot of fields that are fine to leave at zero.
    -Wno-missing-designated-field-initializers
    # For #embed.
    -Wno-c23-extensions
)

# If you change the name of the library, remember to update the
# System.loadLibrary call in DigitCanvas.kt.
add_library(app SHARED $<TARGET_OBJECTS:app_impl>)
target_link_libraries(app PRIVATE android log vulkan)
target_link_options(app
  PRIVATE
    -Wl,--version-script,${CMAKE_SOURCE_DIR}/libapp.map.txt
)
set_target_properties(app
  PROPERTIES
    LINK_DEPENDS ${CMAKE_SOURCE_DIR}/libapp.map.txt
)

option(APP_SOFTWARE_RENDERER "Exercise the CPU fallback on Vulkan devices" OFF)
if(APP_SOFTWARE_RENDERER)
  target_compile_definitions(app_impl PRIVATE APP_SOFTWARE_RENDERER=1)
endif()

option(APP_NATIVE_TESTS "Build GoogleTest for instrumentation" OFF)
if(APP_NATIVE_TESTS)
  find_package(googletest REQUIRED CONFIG)
  find_package(junit-gtest REQUIRED CONFIG)
  add_library(app_tests SHARED
    digit_network_test.cpp
    hint_session_test.cpp
    matmul_test.cpp
  )
  target_compile_features(app_tests PRIVATE cxx_std_20)
  target_compile_options(app_tests PRIVATE -Wno-c23-extensions)
  target_link_libraries(app_tests
    PRIVATE
      $<TARGET_OBJECTS:app_impl>
      googletest::gtest
      googletest::gmock
      junit-gtest::junit-gtest
      android
      log
      vulkan
  )
endif()

# Off by default so that normal builds don't have to download Google Benchmark.
# The nativeBenchmark build type turns this on.
option(APP_BENCHMARKS "Build the native benchmarks" OFF)
if(APP_BENCHMARKS)
  include(FetchContent)
  # Google Benchmark has its own idea of what clang-tidy should warn about.
  set(CMAKE_CXX_CLANG_TIDY "")
  set(BENCHMARK_ENABLE_TESTING OFF)
  set(BENCHMARK_ENABLE_INSTALL OFF)
  FetchContent_Declare(benchmark
    URL https://github.com/google/benchmark/archive/refs/tags/v1.10.0.tar.gz
    URL_HASH SHA256=acc5c7c0fbed855c4aaa2d7c3c36fb82b0c15c28f4e151e3f679c2fc0aa404af
    EXCLUDE_FROM_ALL
    SYSTEM
  )
  FetchContent_MakeAvailable(benchmark)

  set(CMAKE_CXX_CLANG_TIDY ${CLANG_TIDY_PATH} "-checks=android-*")
  add_executable(app_benchmarks app_benchmark.cpp $<TARGET_OBJECTS:app_impl>)
  target_compile_features(app_benchmarks PRIVATE cxx_std_20)
  target_link_libraries(app_benchmarks PRIVATE
    benchmark::benchmark_main android log vulkan)
endif()
