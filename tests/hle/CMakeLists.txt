cmake_minimum_required(VERSION 3.16)
project(fzero_hle C CXX)
get_filename_component(root "../.." ABSOLUTE)
set(rt "${root}/snesrecomp-go/runtime")
set(BUILD_TESTING OFF CACHE BOOL "")
add_compile_definitions(
    SNESRECOMP_MINIMAL_ACTIVATION_STACK=1
    SNESRECOMP_COMPACT_SHIPPING=1 SNESRECOMP_FAST_BUS=2 SNESRECOMP_FAST_WRAM_CALLS=1
    SNESRECOMP_BLOCK_TRACE_MODE=SNESRECOMP_BLOCK_TRACE_LATEST
    SNESRECOMP_TRACE=0 SNESRECOMP_TRACE_RECORDER=0 SNESRECOMP_REVERSE_DEBUG=0
    SNESRECOMP_WATCHDOG=0 SNESRECOMP_COUNT_WATCHDOG_HEADERS=0)
option(FZERO_CHECK_PROMOTED "Check the generated cartridge sources" OFF)
if(FZERO_CHECK_PROMOTED)
    add_compile_definitions(FZERO_CHECK_PROMOTED=1 SNESRECOMP_PROMOTED_COUNTS=4096)
endif()
add_subdirectory("${rt}" runtime EXCLUDE_FROM_ALL)
set(FZERO_GENERATED_DIR "${root}/build/gen" CACHE PATH "Guest code for the HLE comparison")
file(GLOB banks "${FZERO_GENERATED_DIR}/*.c")
if(NOT banks)
    message(FATAL_ERROR "Build FZeroDS first to generate the guest routines")
endif()
# Only intercept the generated predicate calls. Both executions enter via
# the real dispatch row, including the JSR frame and the return machinery.
foreach(name IN ITEMS Map Course Velocity Project Driver Accel Octant Field Opponent Height Hover Opponents)
    set_property(SOURCE ${banks} APPEND PROPERTY COMPILE_DEFINITIONS
        "FZero${name}Ready=Test${name}Ready")
endforeach()
add_executable(check_hle test.c "${root}/port/tables.c" "${root}/port/course.c" "${root}/port/motion.c"
    "${root}/port/driving.c" "${root}/port/direction.c"
    "${rt}/examples/minimal_game/game_module.c" ${banks})
target_link_libraries(check_hle PRIVATE snesrecomp::runtime)
target_include_directories(check_hle PRIVATE "${root}/port" "${rt}/src" "${rt}/examples/minimal_game" "${FZERO_GENERATED_DIR}")
