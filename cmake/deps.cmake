#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# Pinned sources of every third-party dependency fetched at configure time.
#
# The pins live in cmake/deps.json, which flake.nix also reads: one entry per dependency, with
# either "git" + "rev" or "url", and the Nix hash of the sources ("hash", unused by CMake). Bump a
# pin with utilities/update_dep.sh, which also recomputes the hash.
#
# The sources are downloaded unchanged with FetchContent. The C++ libraries (json, muparser,
# spdlog, googletest) are built by their own CMake projects (cmake/<dep>.cmake). The polyhedral
# libraries are built by pesto's own CMake definitions in cmake/deps/<name>/, added by
# pesto_add_dep(), except trahrhe, a CMake project added as a subproject by
# pesto_add_cmake_dep(). When a vendored archive ${PESTO_VENDOR_DIR}/<name>.tar.gz exists (release
# source tarballs ship them, see utilities/release/vendor_deps.sh) it is used instead of the
# network. Git submodules of the dependencies are never fetched.
#
# Script mode, used by the release scripts, prints one "name|url|rev" line per dep (rev is empty
# for archive downloads):
#   cmake -DPESTO_DEPS_LIST=ON -P cmake/deps.cmake
#
# Test-only benchmark sources (test/regression/benchmarks.cmake) are not listed here: they are
# not needed to build pesto.

set(PESTO_DEPS "")

# pesto_dep(<name> GIT <url> TAG <rev>) or pesto_dep(<name> URL <url>), called for each entry of
# deps.json
function(pesto_dep name)
    cmake_parse_arguments(D "" "GIT;TAG;URL" "" ${ARGN})
    set(PESTO_DEPS ${PESTO_DEPS} ${name} PARENT_SCOPE)
    set(PESTO_DEP_${name}_GIT "${D_GIT}" PARENT_SCOPE)
    set(PESTO_DEP_${name}_TAG "${D_TAG}" PARENT_SCOPE)
    set(PESTO_DEP_${name}_URL "${D_URL}" PARENT_SCOPE)
endfunction()

# Read the pins from deps.json
set(_deps_json_file "${CMAKE_CURRENT_LIST_DIR}/deps.json")
file(READ "${_deps_json_file}" _deps_json)
if(NOT CMAKE_SCRIPT_MODE_FILE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_deps_json_file}")
endif()
string(JSON _deps_count LENGTH "${_deps_json}")
math(EXPR _deps_last "${_deps_count} - 1")
foreach(_i RANGE ${_deps_last})
    string(JSON _name MEMBER "${_deps_json}" ${_i})
    set(_args "")
    foreach(_key IN ITEMS git rev url)
        string(JSON _val ERROR_VARIABLE _err GET "${_deps_json}" ${_name} ${_key})
        if(NOT _err)
            string(TOUPPER ${_key} _kw)
            if(_kw STREQUAL "REV")
                set(_kw TAG)
            endif()
            list(APPEND _args ${_kw} "${_val}")
        endif()
    endforeach()
    pesto_dep(${_name} ${_args})
endforeach()

if(CMAKE_SCRIPT_MODE_FILE)
    if(PESTO_DEPS_LIST)
        foreach(dep IN LISTS PESTO_DEPS)
            if(PESTO_DEP_${dep}_GIT)
                set(_line "${dep}|${PESTO_DEP_${dep}_GIT}|${PESTO_DEP_${dep}_TAG}")
            else()
                set(_line "${dep}|${PESTO_DEP_${dep}_URL}|")
            endif()
            execute_process(COMMAND ${CMAKE_COMMAND} -E echo "${_line}")
        endforeach()
    endif()
    return()
endif()

include(FetchContent)

set(PESTO_VENDOR_DIR
    "${CMAKE_SOURCE_DIR}/vendor"
    CACHE PATH "Directory holding vendored dependency archives (<name>.tar.gz)"
)

# Sets <outvar> to the FetchContent_Declare download arguments of <name>.
function(pesto_dep_source_args name outvar)
    if(NOT DEFINED PESTO_DEP_${name}_GIT)
        message(FATAL_ERROR "pesto_dep_source_args: unknown dependency '${name}'")
    endif()
    set(_vendored "${PESTO_VENDOR_DIR}/${name}.tar.gz")
    if(EXISTS "${_vendored}")
        message(STATUS "${name}: using vendored ${_vendored}")
        set(_args URL "${_vendored}" DOWNLOAD_EXTRACT_TIMESTAMP true)
    elseif(PESTO_DEP_${name}_GIT)
        set(_args GIT_REPOSITORY "${PESTO_DEP_${name}_GIT}" GIT_TAG "${PESTO_DEP_${name}_TAG}")
    else()
        set(_args URL "${PESTO_DEP_${name}_URL}" DOWNLOAD_EXTRACT_TIMESTAMP true)
    endif()
    set(${outvar} "${_args}" PARENT_SCOPE)
endfunction()

# pesto_add_dep(<name>): downloads the pinned sources of <name> and builds them with
# cmake/deps/<name>/CMakeLists.txt, which finds them in PESTO_DEP_SOURCE_DIR.
function(pesto_add_dep name)
    message(STATUS "Fetching ${name}")
    pesto_dep_source_args(${name} _src)
    # SOURCE_SUBDIR points nowhere: the upstream build files are never used. GIT_SUBMODULES ""
    # (inline: an empty element would not survive a list variable) skips the submodules, which
    # only bundle other dependencies pesto builds itself. CMake < 3.30 drops that empty argument in
    # its ExternalProject sub-build (no CMP0168), so the submodules are cloned anyway, but not used.
    fetchcontent_declare(${name} ${_src} GIT_SUBMODULES "" SOURCE_SUBDIR pesto-do-not-build)
    fetchcontent_makeavailable(${name})
    fetchcontent_getproperties(${name} SOURCE_DIR PESTO_DEP_SOURCE_DIR)
    add_subdirectory(
        ${PROJECT_SOURCE_DIR}/cmake/deps/${name} ${CMAKE_BINARY_DIR}/_deps/${name}-pesto
        EXCLUDE_FROM_ALL
    )
endfunction()

# pesto_add_cmake_dep(<name>): downloads the pinned sources of <name> and builds them with their
# own CMake project, as a subproject excluded from the default target. Set the project's options
# as normal variables before calling it.
function(pesto_add_cmake_dep name)
    message(STATUS "Fetching ${name}")
    pesto_dep_source_args(${name} _src)
    fetchcontent_declare(${name} ${_src} GIT_SUBMODULES "" EXCLUDE_FROM_ALL)
    fetchcontent_makeavailable(${name})
endfunction()

include(${CMAKE_CURRENT_LIST_DIR}/deps/common.cmake)
