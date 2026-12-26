cmake_minimum_required(VERSION 3.22.1)
project(guest_runtime LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra -Werror)

add_library(guest_runtime SHARED
  core_share.c
  frame_queue.c
  guest_hints.c
  guest_process.c
  run_in_process.c
  warm_start/warm_start.c)
target_include_directories(guest_runtime PUBLIC include)
target_link_libraries(guest_runtime PRIVATE android nativewindow)

# These are loaded into guest programs, so they can't depend on this library. The
# first one is for programs that use Android's C library. The other doesn't name
# a C library, so that glibc's loader accepts it, and doesn't have Android's
# compact relocations, which glibc's loader ignores.
foreach(name warm_start warm_start_glibc)
  add_library(${name} SHARED warm_start/preload.c)
  target_compile_options(${name} PRIVATE -O2 -ffreestanding -fno-stack-protector)
endforeach()
target_compile_definitions(warm_start_glibc PRIVATE WARM_START_GLIBC)
target_link_options(warm_start_glibc PRIVATE -nostdlib -Wl,-z,undefs
  -Wl,--pack-dyn-relocs=none -Wl,--hash-style=both)

option(GUEST_RUNTIME_TESTS "Build what the device tests need" OFF)
if(GUEST_RUNTIME_TESTS)
  set(tests ${CMAKE_CURRENT_SOURCE_DIR}/../../androidTest/cpp)
  add_library(guest_runtime_tests SHARED ${tests}/guest_runtime_tests.c)
  add_library(starts_a_thread SHARED ${tests}/starts_a_thread.c)
  target_link_libraries(guest_runtime_tests PRIVATE guest_runtime android)

  # Android only installs files with names like libraries, and only programs that
  # are installed with the app can be started.
  foreach(program guest_program core_share_bench)
    add_executable(${program} ${tests}/${program}.c)
    target_compile_options(${program} PRIVATE -O2)
    set_target_properties(${program} PROPERTIES
      OUTPUT_NAME lib${program}.so
      RUNTIME_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY})
  endforeach()
  target_include_directories(guest_program PRIVATE include)
  target_sources(core_share_bench PRIVATE core_share.c)
  target_include_directories(core_share_bench PRIVATE include)
endif()
