#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#


cmake_minimum_required(VERSION 3.28...3.30)
project(pestoProject LANGUAGES C CXX)

function(dump_cmake_variables)
    get_cmake_property(_variableNames VARIABLES)
    list(SORT _variableNames)
    foreach(_variableName ${_variableNames})
        if((NOT DEFINED ARGV0) OR _variableName MATCHES ${ARGV0})
            message(STATUS "${_variableName}=${${_variableName}}")
        endif()
    endforeach()
endfunction()

# Pesto version. It comes from the VERSION file: X.Y.Z, plus a suffix such as -dev
# between releases. flake.nix and utilities/release/release.sh read the same file.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" _pesto_version_line LIMIT_COUNT 1)
if(NOT _pesto_version_line MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)(-[0-9A-Za-z.-]+)?$")
    message(FATAL_ERROR "VERSION: expected X.Y.Z or X.Y.Z-suffix, got '${_pesto_version_line}'")
endif()
set(PESTO_VERSION_MAJOR ${CMAKE_MATCH_1})
set(PESTO_VERSION_MINOR ${CMAKE_MATCH_2})
set(PESTO_VERSION_PATCH ${CMAKE_MATCH_3})
# appended to the version string (empty for a release)
set(PESTO_VERSION_SUFFIX "${CMAKE_MATCH_4}")
set(PESTO_VERSION
    ${PESTO_VERSION_MAJOR}.${PESTO_VERSION_MINOR}.${PESTO_VERSION_PATCH}${PESTO_VERSION_SUFFIX})
# re-run configure when VERSION changes
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

set(PESTO_SOURCE_HEADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/lib/include)
set(PESTO_BINARY_HEADER_DIR ${CMAKE_CURRENT_BINARY_DIR}/include)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

# Default to Release build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Set the C standard
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -Wextra")

# Set the C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra")

option(PESTO_BUILD_TESTS "Configure the test suite (fetches googletest and the benchmark sources)" ON)

# Pinned dependency sources (and vendored-archive switch)
include(cmake/deps.cmake)

# ##################################################################################################
# Dependencies
# ##################################################################################################
find_package(Git REQUIRED)
find_package(Doxygen)

# Miscellaneous dependencies

# json
include(cmake/json.cmake)

# muparser
include(cmake/muparser.cmake)

# gtest
if(PESTO_BUILD_TESTS)
    include(cmake/gtest.cmake)
endif()

# spdlog
include(cmake/spdlog.cmake)

# Polyhedral libraries, built from their pinned sources by cmake/deps/<name>/ (in dependency
# order)
foreach(dep IN ITEMS piplib osl isl polylib candl clan cloog pluto barvinok)
    pesto_add_dep(${dep})
endforeach()

# trahrhe is built by its own CMake project: the library only, against the barvinok above
# (barvinok::barvinok), and without its install rules.
set(BUILD_CLI OFF)
set(TRAHRHE_BUILD_TESTS OFF)
set(TRAHRHE_INSTALL OFF)
pesto_add_cmake_dep(trahrhe)


# ##################################################################################################
# libpesto
# ##################################################################################################
add_subdirectory(lib)

# ##################################################################################################
# pesto-cli
# ##################################################################################################
add_subdirectory(cli)


# ##################################################################################################
# Tests
# ##################################################################################################
if(PESTO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(test EXCLUDE_FROM_ALL)
endif()
include(cmake/compiler_checks.cmake)

# TODO: Documentation if(DOXYGEN_FOUND) configure_file(${CMAKE_CURRENT_SOURCE_DIR}/doc/Doxyfile.in
# ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile @ONLY) add_custom_target(doc ${DOXYGEN_EXECUTABLE}
# ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR} COMMENT
# "Generating API documentation with Doxygen" VERBATIM ) endif()




# ##################################################################################################
# Installation: the pesto command only (libpesto and its dependencies are build-internal)
# ##################################################################################################
include(GNUInstallDirs)
install(TARGETS pesto-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Print configuration summary
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "C compiler: ${CMAKE_C_COMPILER}")
message(STATUS "C flags: ${CMAKE_C_FLAGS}")
message(STATUS "C++ compiler: ${CMAKE_CXX_COMPILER}")
message(STATUS "C++ flags: ${CMAKE_CXX_FLAGS}")
message(STATUS "Linker flags: ${CMAKE_EXE_LINKER_FLAGS}")
message(STATUS "Install prefix: ${CMAKE_INSTALL_PREFIX}")
