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
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)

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

# --- The game: decomp C, unmodified, as the 1997 compiler saw it -------------------------
option(BOF3_OVERLAYS "Build every overlay image (off: the executable and GAME.EMI #0 only)" ON)
set(BOF3_SHIM_PSYQ37 "${CMAKE_CURRENT_SOURCE_DIR}/src/shim/psyq37")
# LANGUAGE_C: the MIPS compiler predefined it and PsyQ's kernel.h hides its records without it.
# -w: the 1997 sources trip hundreds of modern warnings; the survey (tools/survey) counts them.
# PS1 C semantics: char is unsigned, overflow wraps, any pointer may alias, address 0 is RAM.
# -fkeep-static-functions: handler tables in retail data reach static functions the C never
# calls by name; kept bodies also keep the standard calling convention the dispatcher needs.
set(BOF3_GAME_DEFINES BOF3_PORT LANGUAGE_C _LANGUAGE_C)
set(BOF3_GAME_OPTIONS -w -funsigned-char -fwrapv -fno-strict-aliasing -fno-delete-null-pointer-checks -fno-pic
    -fkeep-static-functions)
set(BOF3_GAME_PRELUDE "${BOF3_SHIM_PSYQ37}/bof3_port.h")
set(BOF3_GAME_INCLUDES "${BOF3_DECOMP_DIR}/src" "${BOF3_DECOMP_DIR}/include" "${BOF3_DECOMP_DIR}/include/psyq")

function(bof3_game_target target)
    set_target_properties(${target} PROPERTIES C_STANDARD 90 C_EXTENSIONS ON)
    target_include_directories(${target} BEFORE PRIVATE "${BOF3_SHIM_PSYQ37}")
    target_include_directories(${target} PRIVATE ${BOF3_GAME_INCLUDES})
    target_compile_definitions(${target} PRIVATE ${BOF3_GAME_DEFINES})
    target_compile_options(${target} PRIVATE "SHELL:-include ${BOF3_GAME_PRELUDE}" ${BOF3_GAME_OPTIONS})
endfunction()

# --- Generated from the decomp: units, PS1 symbol addresses, dispatch entries -------------
set(BOF3_GEN "${CMAKE_BINARY_DIR}/gen")
set(BOF3_RESIDENT_IMAGES exe/slus_004_22 emi/etc/game/00)
set(BOF3_GEN_ARGS --decomp "${BOF3_DECOMP_DIR}")
foreach(image IN LISTS BOF3_RESIDENT_IMAGES)
    list(APPEND BOF3_GEN_ARGS --image ${image})
endforeach()
if(BOF3_OVERLAYS)
    list(APPEND BOF3_GEN_ARGS --overlays)
endif()
# Units that do not compile yet are left out (listed in gen/dropped_units.txt); their
# functions reach the dispatcher as PS1 addresses with no native body.
set(probe_flags -std=gnu89 -include "${BOF3_GAME_PRELUDE}" ${BOF3_GAME_OPTIONS} -I${BOF3_SHIM_PSYQ37})
foreach(d IN LISTS BOF3_GAME_DEFINES)
    list(APPEND probe_flags -D${d})
endforeach()
foreach(i IN LISTS BOF3_GAME_INCLUDES)
    list(APPEND probe_flags -I${i})
endforeach()
list(JOIN probe_flags " " probe_flags)
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_image.py" ${BOF3_GEN_ARGS}
        --probe-cc "${CMAKE_C_COMPILER} ${CMAKE_C_FLAGS}" --probe-flags "${probe_flags}"
        --unit-fixes "${CMAKE_CURRENT_SOURCE_DIR}/cmake/unit_fixes.toml"
        --probe-report "${BOF3_GEN}/dropped_units.txt"
        --cmake-out "${BOF3_GEN}/units.cmake"
        --ld-out "${BOF3_GEN}/resident.ld"
        --entries-out "${BOF3_GEN}/resident.json"
        --sdk-out "${BOF3_GEN}/sdk_names.txt"
    RESULT_VARIABLE gen_result)
if(NOT gen_result EQUAL 0)
    message(FATAL_ERROR "tools/gen_image.py failed")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_image.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/unit_fixes.toml"
    "${BOF3_DECOMP_DIR}/build/meson/compile_commands.json")

# Each overlay image: its units as an object library, then its own namespace and addresses
# (tools/prefix_image.py) as a static archive with a linker-script fragment.
function(bof3_add_overlay image prefix elf)
    string(REGEX REPLACE "__$" "" name "${prefix}")
    add_library(${name} OBJECT ${ARGN})
    bof3_game_target(${name})
    set(out "${BOF3_GEN}/ov/${name}")
    add_custom_command(
        OUTPUT "${out}.a" "${out}.ld" "${out}.json"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/prefix_image.py"
            --elf "${elf}" --prefix ${prefix} --resident "${BOF3_GEN}/resident.ld" --sdk "${BOF3_GEN}/sdk_names.txt"
            --objcopy "${CMAKE_OBJCOPY}" --ar "${CMAKE_AR}" --out "${out}" "$<TARGET_OBJECTS:${name}>"
        DEPENDS ${name} "$<TARGET_OBJECTS:${name}>" "${elf}" "${BOF3_GEN}/resident.ld" "${BOF3_GEN}/sdk_names.txt"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/prefix_image.py"
        COMMAND_EXPAND_LISTS
        COMMENT "Namespacing overlay ${image}")
    set_property(GLOBAL APPEND PROPERTY BOF3_OVERLAY_ARCHIVES "${out}.a")
    set_property(GLOBAL APPEND PROPERTY BOF3_OVERLAY_ENTRIES "${out}.json")
    set_property(GLOBAL APPEND PROPERTY BOF3_OVERLAY_SCRIPTS "${out}.ld")
endfunction()

include("${BOF3_GEN}/units.cmake")
add_library(bof3_game OBJECT ${BOF3_GAME_UNITS})
bof3_game_target(bof3_game)

get_property(overlay_archives GLOBAL PROPERTY BOF3_OVERLAY_ARCHIVES)
get_property(overlay_entries GLOBAL PROPERTY BOF3_OVERLAY_ENTRIES)
get_property(overlay_scripts GLOBAL PROPERTY BOF3_OVERLAY_SCRIPTS)
add_custom_command(
    OUTPUT "${BOF3_GEN}/dispatch_table.cpp" "${BOF3_GEN}/overlays.ld"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_dispatch.py"
        --resident "${BOF3_GEN}/resident.json" --table-out "${BOF3_GEN}/dispatch_table.cpp"
        --ld-out "${BOF3_GEN}/overlays.ld" ${overlay_entries}
    DEPENDS "${BOF3_GEN}/resident.json" ${overlay_entries} "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_dispatch.py"
    COMMENT "Merging the dispatch table")
add_custom_command(
    OUTPUT "${BOF3_GEN}/disc_layout.cpp"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_disc_layout.py"
        "${BOF3_DECOMP_DIR}/config/disc.toml" "${BOF3_GEN}/disc_layout.cpp"
    DEPENDS "${BOF3_DECOMP_DIR}/config/disc.toml" "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_disc_layout.py"
    COMMENT "Generating the disc layout")

# --- The port: platform and shim, C++20 around the game ----------------------------------
add_executable(bof3
    src/platform/main.cpp
    src/platform/address_space.cpp
    src/platform/config.cpp
    src/platform/call_redirect.cpp
    src/platform/disc_source.cpp
    src/platform/psx_exe.cpp
    $<IF:$<BOOL:${WIN32}>,src/platform/os_windows.cpp,src/platform/os_posix.cpp>
    src/shim/cd.cpp
    src/shim/gpu.cpp
    src/shim/kernel.cpp
    src/shim/missing.cpp
    "${BOF3_GEN}/dispatch_table.cpp"
    "${BOF3_GEN}/disc_layout.cpp"
    $<TARGET_OBJECTS:bof3_game>)
add_dependencies(bof3 psyz_port)
target_include_directories(bof3 PRIVATE src "${CMAKE_CURRENT_SOURCE_DIR}/third_party/psyz/psyz/include")
target_include_directories(bof3 SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tomlplusplus/include")
target_compile_options(bof3 PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti -Wall -Wextra>)
target_compile_definitions(bof3 PRIVATE __psyz)
# The game's globals resolve to their PS1 addresses through the generated scripts; a
# script assignment overrides the object's own definition.
target_link_options(bof3 PRIVATE -no-pie "LINKER:${BOF3_GEN}/resident.ld" "LINKER:${BOF3_GEN}/overlays.ld")
if(overlay_archives)
    target_link_options(bof3 PRIVATE "LINKER:--whole-archive" ${overlay_archives} "LINKER:--no-whole-archive")
endif()
target_link_libraries(bof3 PRIVATE "${BOF3_PSYZ_LIB}" SDL3::SDL3 OpenSSL::Crypto ${CMAKE_DL_LIBS} m)
set_property(TARGET bof3 APPEND PROPERTY LINK_DEPENDS "${BOF3_GEN}/resident.ld" "${BOF3_GEN}/overlays.ld"
    ${overlay_archives} ${overlay_scripts})
