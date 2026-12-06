cmake_minimum_required(VERSION 3.21..3.31)

project(bof3_port LANGUAGES C CXX)

# The port reproduces the PS1 address space, so the host must be 32-bit:
# configure with -DCMAKE_TOOLCHAIN_FILE=cmake/i686-linux.cmake (see README).
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "bof3-port builds for a 32-bit host; use cmake/i686-linux.cmake")
endif()

set(BOF3_DECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../bof3/decomp" CACHE PATH
    "The bof3-decomp checkout, configured and built (its build/meson holds the units and image ELFs)")
get_filename_component(BOF3_DECOMP_DIR "${BOF3_DECOMP_DIR}" ABSOLUTE)
if(NOT EXISTS "${BOF3_DECOMP_DIR}/build/meson/compile_commands.json")
    message(FATAL_ERROR "${BOF3_DECOMP_DIR}/build/meson is not configured: run the decomp's setup and build first")
endif()

find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE OFF)

# --- PsyZ, built as itself (its own headers and __psyz layouts) -------------------------
add_subdirectory(third_party/psyz/psyz "${CMAKE_BINARY_DIR}/psyz" EXCLUDE_FROM_ALL)

# The shim defines the PsyQ 3.7 entry points whose records differ from PsyZ's (GPU
# packets, ordering tables, DRAWENV). A renamed copy of libpsyz.a keeps PsyZ's own
# versions reachable as psyz_<name> and out of the way of the shim's.
set(BOF3_PSYZ_RENAMES "${CMAKE_CURRENT_SOURCE_DIR}/src/shim/psyz_renames.txt")
set(BOF3_PSYZ_LIB "${CMAKE_BINARY_DIR}/libpsyz_port.a")
add_custom_command(
    OUTPUT "${BOF3_PSYZ_LIB}"
    COMMAND "${CMAKE_OBJCOPY}" "--redefine-syms=${BOF3_PSYZ_RENAMES}" "$<TARGET_FILE:psyz>" "${BOF3_PSYZ_LIB}"
    DEPENDS psyz "${BOF3_PSYZ_RENAMES}"
    COMMENT "Renaming the PsyZ entry points the shim replaces")
add_custom_target(psyz_port DEPENDS "${BOF3_PSYZ_LIB}")

# --- Generated from the decomp: unit list, PS1 symbol addresses, dispatch table --------
set(BOF3_GEN "${CMAKE_BINARY_DIR}/gen")
set(BOF3_RESIDENT_IMAGES exe/slus_004_22 emi/etc/game/00)
set(BOF3_GEN_ARGS --decomp "${BOF3_DECOMP_DIR}" --blocked "${CMAKE_CURRENT_SOURCE_DIR}/config/blocked_units.txt")
foreach(image IN LISTS BOF3_RESIDENT_IMAGES)
    list(APPEND BOF3_GEN_ARGS --image ${image})
endforeach()
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_image.py" ${BOF3_GEN_ARGS}
        --cmake-out "${BOF3_GEN}/resident_units.cmake"
        --ld-out "${BOF3_GEN}/resident.ld"
        --table-out "${BOF3_GEN}/resident_table.cpp"
    RESULT_VARIABLE gen_result)
if(NOT gen_result EQUAL 0)
    message(FATAL_ERROR "tools/gen_image.py failed")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/config/blocked_units.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_image.py"
    "${BOF3_DECOMP_DIR}/build/meson/compile_commands.json")
include("${BOF3_GEN}/resident_units.cmake")

# --- The game: decomp C, unmodified, as the 1997 compiler saw it -------------------------
add_library(bof3_game OBJECT ${BOF3_GAME_UNITS})
set_target_properties(bof3_game PROPERTIES C_STANDARD 90 C_EXTENSIONS ON)
target_include_directories(bof3_game BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/shim/psyq37")
target_include_directories(bof3_game PRIVATE "${BOF3_DECOMP_DIR}/src" "${BOF3_DECOMP_DIR}/include"
    "${BOF3_DECOMP_DIR}/include/psyq")
# LANGUAGE_C: the MIPS compiler predefined it and PsyQ's kernel.h hides its records without it.
target_compile_definitions(bof3_game PRIVATE BOF3_PORT LANGUAGE_C _LANGUAGE_C)
# -w: the 1997 sources trip hundreds of modern warnings; the survey (tools/survey) counts them.
# PS1 C semantics: char is unsigned, overflow wraps, any pointer may alias, address 0 is RAM.
target_compile_options(bof3_game PRIVATE "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/src/shim/psyq37/bof3_port.h")
target_compile_options(bof3_game PRIVATE -w -funsigned-char -fwrapv -fno-strict-aliasing
    -fno-delete-null-pointer-checks -fno-pic)

# --- The port: platform and shim, C++20 around the game ----------------------------------
add_executable(bof3
    src/platform/main.cpp
    src/platform/address_space.cpp
    src/platform/config.cpp
    src/platform/disc.cpp
    src/platform/dispatch.cpp
    src/platform/psx_exe.cpp
    src/shim/cd.cpp
    src/shim/gpu.cpp
    src/shim/kernel.cpp
    src/shim/missing.cpp
    "${BOF3_GEN}/resident_table.cpp"
    $<TARGET_OBJECTS:bof3_game>)
add_dependencies(bof3 psyz_port)
target_include_directories(bof3 PRIVATE src "${CMAKE_CURRENT_SOURCE_DIR}/third_party/psyz/psyz/include")
target_compile_options(bof3 PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti -Wall -Wextra>)
target_compile_definitions(bof3 PRIVATE __psyz)
# The game's globals resolve to their PS1 addresses through the generated script; a
# script assignment overrides the object's own definition.
target_link_options(bof3 PRIVATE -no-pie "LINKER:${BOF3_GEN}/resident.ld")
target_link_libraries(bof3 PRIVATE "${BOF3_PSYZ_LIB}" SDL3::SDL3 ${CMAKE_DL_LIBS} m)
set_property(TARGET bof3 APPEND PROPERTY LINK_DEPENDS "${BOF3_GEN}/resident.ld")
