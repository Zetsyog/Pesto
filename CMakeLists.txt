#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#

cmake_minimum_required(VERSION 3.28...3.30)

# Pesto version. It comes from the VERSION file: X.Y.Z, plus a suffix such as -dev between releases.
# flake.nix and utilities/release/release.sh read the same file.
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
	${PESTO_VERSION_MAJOR}.${PESTO_VERSION_MINOR}.${PESTO_VERSION_PATCH}${PESTO_VERSION_SUFFIX}
)
# re-run configure when VERSION changes
set_property(
	DIRECTORY
	APPEND
	PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION"
)

project(
	pesto
	VERSION ${PESTO_VERSION_MAJOR}.${PESTO_VERSION_MINOR}.${PESTO_VERSION_PATCH}
	DESCRIPTION "Polyhedral Extensible loop-neST Optimizer"
	LANGUAGES C CXX
)

set(PESTO_SOURCE_HEADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/lib/include)
set(PESTO_BINARY_HEADER_DIR ${CMAKE_CURRENT_BINARY_DIR}/include)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

# ##################################################################################################
# Options (see doc/cmake.md). As a subproject, pesto builds only libpesto and what it needs.
# ##################################################################################################
option(PESTO_BUILD_LIB "Build libpesto (OFF: only the polyhedral libraries of polyhedral/)" ON)
option(PESTO_BUILD_CLI "Build the pesto command" ${PROJECT_IS_TOP_LEVEL})
option(PESTO_BUILD_TESTS "Configure the test suite (fetches googletest and the benchmark sources)"
	   ${PROJECT_IS_TOP_LEVEL}
)
option(PESTO_INSTALL
	   "Generate the install rules (pesto command, libraries, headers, CMake packages)"
	   ${PROJECT_IS_TOP_LEVEL}
)
if(PESTO_BUILD_CLI AND NOT PESTO_BUILD_LIB)
	message(FATAL_ERROR "PESTO_BUILD_CLI needs PESTO_BUILD_LIB")
endif()
# What libpesto is built with (see doc/cmake.md). isl and osl are always built. A library switched
# off is neither fetched, built nor linked, and the passes that need it are left out. The libraries
# only the passes use follow PESTO_BUILD_PASSES by default: -DPESTO_BUILD_PASSES=OFF alone gives the
# smallest libpesto.
option(PESTO_BUILD_PASSES "Build the passes (OFF: the core of libpesto only)" ON)
option(PESTO_WITH_CLAN "Build clan, the C frontend (pesto::read_source)" ON)
option(PESTO_WITH_CLOOG "Build CLooG, the clast IR and the code generation passes"
	   ${PESTO_BUILD_PASSES}
)
# Without GMP, isl uses imath, osl and CLooG 64-bit integers, and Pluto and trahrhe (which need GMP)
# are left out, whatever PESTO_WITH_PLUTO and PESTO_WITH_TRAHRHE say.
option(PESTO_WITH_GMP "Build with GMP (OFF: imath and 64-bit integers, without Pluto and trahrhe)"
	   ON
)
include(CMakeDependentOption)
cmake_dependent_option(
	PESTO_WITH_PLUTO "Build Pluto (with candl and piplib) and the pluto pass" ${PESTO_BUILD_PASSES}
	"PESTO_WITH_GMP" OFF
)
cmake_dependent_option(
	PESTO_WITH_TRAHRHE
	"Build trahrhe (with barvinok, polylib and iscc) and the tiling passes that use it"
	${PESTO_BUILD_PASSES} "PESTO_WITH_GMP" OFF
)
if(NOT PESTO_WITH_GMP)
	message(STATUS "Without GMP: Pluto and trahrhe are left out")
endif()
option(PESTO_WITH_MUPARSER "Build muparser and the match pass" ${PESTO_BUILD_PASSES})
# The optional libraries, as polyhedral/ and PESTO_WITH_<NAME> name them.
set(PESTO_OPTIONAL_LIBS clan cloog pluto trahrhe muparser)
# The LGPL libraries as shared libraries (see THIRD_PARTY.md): pesto then links them dynamically,
# with the libraries they need (isl, osl), and its command line finds them in ../lib.
option(PESTO_SHARED_LGPL
	   "Build the LGPL libraries (CLooG, clan, PipLib, candl) as shared libraries" OFF
)
if(PESTO_BUILD_TESTS AND NOT PESTO_BUILD_CLI)
	message(FATAL_ERROR "PESTO_BUILD_TESTS needs PESTO_BUILD_CLI")
endif()

# Default to Release build type
if(PROJECT_IS_TOP_LEVEL
   AND NOT CMAKE_BUILD_TYPE
   AND NOT CMAKE_CONFIGURATION_TYPES
)
	set(CMAKE_BUILD_TYPE Release)
endif()

# Language standards of pesto's own code (normal variables: they do not reach a parent project).
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# No C++ modules: without this, CMake scans every source with GCC flags that clang-tidy rejects.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
# Everything built here can go into a consumer's shared library.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# compile_commands.json, for clang-tidy (utilities/check-style.sh) and editors.
if(PROJECT_IS_TOP_LEVEL)
	set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

# Pinned dependency sources (and vendored-archive switch)
include(cmake/deps.cmake)

# ##################################################################################################
# Dependencies
# ##################################################################################################
find_package(Doxygen)

if(PESTO_BUILD_LIB)
	if(PESTO_WITH_MUPARSER)
		include(cmake/muparser.cmake)
	endif()
	include(cmake/spdlog.cmake)
	include(cmake/json.cmake)
endif()
if(PESTO_BUILD_TESTS)
	include(cmake/gtest.cmake)
endif()

# Polyhedral libraries (polyhedral/, the pesto-polyhedral project): what libpesto needs (isl, osl
# and the libraries switched on), plus PESTO_POLYHEDRAL_LIBS. With every switch on, that is every
# library of 'all'. Without libpesto, a top-level build builds them all.
set(PESTO_POLYHEDRAL_REQUIRED "")
if(PESTO_BUILD_LIB)
	list(APPEND PESTO_POLYHEDRAL_REQUIRED isl osl)
	foreach(lib IN LISTS PESTO_OPTIONAL_LIBS)
		string(TOUPPER ${lib} upper)
		if(PESTO_WITH_${upper} AND NOT lib STREQUAL "muparser")
			list(APPEND PESTO_POLYHEDRAL_REQUIRED ${lib})
		endif()
	endforeach()
endif()
if(PROJECT_IS_TOP_LEVEL AND NOT PESTO_BUILD_LIB)
	set(PESTO_POLYHEDRAL_LIBS_DEFAULT all)
else()
	set(PESTO_POLYHEDRAL_LIBS_DEFAULT "")
endif()
# iscc is not linked in, but the TPZ tooling and the tests use it (build/bin/iscc). It comes with
# barvinok, so with PESTO_WITH_TRAHRHE.
set(PESTO_BUILD_ISCC_DEFAULT ${PESTO_BUILD_CLI})
set(PESTO_ISCC_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
set(PESTO_POLYHEDRAL_SHARED_REQUIRED "")
if(PESTO_SHARED_LGPL)
	set(PESTO_POLYHEDRAL_SHARED_REQUIRED clan cloog piplib candl)
endif()
# A build directory configured before the PESTO_WITH_* switches may still hold
# PESTO_POLYHEDRAL_LIBS=all, which builds the libraries switched off anyway.
if(PESTO_BUILD_LIB AND "all" IN_LIST PESTO_POLYHEDRAL_LIBS)
	foreach(lib IN ITEMS clan cloog pluto trahrhe)
		string(TOUPPER ${lib} upper)
		if(NOT PESTO_WITH_${upper})
			message(WARNING "PESTO_POLYHEDRAL_LIBS=all builds ${lib} although PESTO_WITH_${upper} "
							"is OFF: configure with -DPESTO_POLYHEDRAL_LIBS= to leave it out"
			)
		endif()
	endforeach()
endif()
add_subdirectory(polyhedral)

# ##################################################################################################
# libpesto
# ##################################################################################################
if(PESTO_BUILD_LIB)
	add_subdirectory(lib)
endif()

# ##################################################################################################
# pesto-cli
# ##################################################################################################
if(PESTO_BUILD_CLI)
	add_subdirectory(cli)
endif()

# ##################################################################################################
# Tests
# ##################################################################################################
if(PESTO_BUILD_TESTS)
	if(PESTO_WITH_TRAHRHE AND NOT TARGET pesto::iscc)
		message(FATAL_ERROR "PESTO_BUILD_TESTS needs iscc: turn PESTO_BUILD_ISCC on")
	endif()
	enable_testing()
	add_subdirectory(test EXCLUDE_FROM_ALL)
endif()
include(cmake/compiler_checks.cmake)

# TODO: Documentation if(DOXYGEN_FOUND) configure_file(${CMAKE_CURRENT_SOURCE_DIR}/doc/Doxyfile.in
# ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile @ONLY) add_custom_target(doc ${DOXYGEN_EXECUTABLE}
# ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR} COMMENT
# "Generating API documentation with Doxygen" VERBATIM ) endif()

# ##################################################################################################
# Installation: the pesto command, libpesto and its headers, the CMake package pesto (the polyhedral
# libraries install themselves, as the package pesto-polyhedral)
# ##################################################################################################
if(PESTO_INSTALL)
	include(cmake/install.cmake)
endif()

if(NOT PROJECT_IS_TOP_LEVEL)
	return()
endif()

# Print configuration summary
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "C compiler: ${CMAKE_C_COMPILER}")
message(STATUS "C flags: ${CMAKE_C_FLAGS}")
message(STATUS "C++ compiler: ${CMAKE_CXX_COMPILER}")
message(STATUS "C++ flags: ${CMAKE_CXX_FLAGS}")
message(STATUS "Linker flags: ${CMAKE_EXE_LINKER_FLAGS}")
message(STATUS "Install prefix: ${CMAKE_INSTALL_PREFIX}")
