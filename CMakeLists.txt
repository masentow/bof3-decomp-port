cmake_minimum_required(VERSION 3.21..3.31)

project(bof3_port LANGUAGES C CXX)

# The port reproduces the PS1 address space, so the host must be 32-bit:
# configure with -DCMAKE_TOOLCHAIN_FILE=cmake/i686-linux.cmake (see README).
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(
        FATAL_ERROR
        "bof3-port builds for a 32-bit host; use cmake/i686-linux.cmake"
    )
endif()

set(BOF3_DECOMP_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../bof3/decomp"
    CACHE PATH
    "The bof3-decomp checkout, configured and built (its build/meson holds the units and image ELFs)"
)
get_filename_component(BOF3_DECOMP_DIR "${BOF3_DECOMP_DIR}" ABSOLUTE)

find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE OFF)

# --- The port core: the PS1 address space, program images, the disc -------------------
add_library(
    bof3_core
    STATIC
    src/platform/address_space.cpp
    src/platform/call_hooks.cpp
    src/platform/call_redirect.cpp
    src/platform/disc_source.cpp
    src/platform/overlay_registry.cpp
    src/platform/psx_exe.cpp
    $<IF:$<BOOL:${WIN32}>,src/platform/os_windows.cpp,src/platform/os_posix.cpp>
)
target_include_directories(bof3_core PUBLIC src)
target_compile_options(
    bof3_core
    PUBLIC -fno-exceptions -fno-rtti
    PRIVATE -Wall -Wextra -Werror
)
target_link_libraries(bof3_core PUBLIC OpenSSL::Crypto)

if(NOT WIN32) # the tests fork to watch the trap end a process
    enable_testing()
    add_executable(bof3_core_tests tests/core_tests.cpp)
    target_link_libraries(bof3_core_tests PRIVATE bof3_core)
    target_compile_options(bof3_core_tests PRIVATE -Wall -Wextra -Werror)
    target_link_options(bof3_core_tests PRIVATE -no-pie)
    add_test(NAME core COMMAND bof3_core_tests)
endif()

# --- The game, when a built decomp is there ----------------------------------------------
if(EXISTS "${BOF3_DECOMP_DIR}/build/meson/compile_commands.json")
    include(cmake/game.cmake)
else()
    message(
        STATUS
        "No built decomp at ${BOF3_DECOMP_DIR}: the port core and its tests only "
        "(set BOF3_DECOMP_DIR to build the game)"
    )
endif()
