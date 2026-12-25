#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# pesto-polyhedral: the polyhedral libraries pesto builds from pinned sources, usable without pesto
# (see doc/polyhedral.md). pesto's root CMakeLists.txt adds it with add_subdirectory(); it can also
# be configured on its own, or fetched with FetchContent(... SOURCE_SUBDIR polyhedral).
#
# Every library <name> is the target pesto::<name>.

cmake_minimum_required(VERSION 3.28...3.30)

# The version is pesto's: read it from the VERSION file, its single source of truth (X.Y.Z, plus a
# suffix such as -dev between releases).
file(STRINGS ${CMAKE_CURRENT_LIST_DIR}/../VERSION _pesto_version_line LIMIT_COUNT 1)
if(NOT _pesto_version_line MATCHES "^([0-9]+\\.[0-9]+\\.[0-9]+)")
	message(FATAL_ERROR "VERSION: expected X.Y.Z or X.Y.Z-suffix, got '${_pesto_version_line}'")
endif()
set(_pesto_polyhedral_version ${CMAKE_MATCH_1})
project(
	pesto-polyhedral
	VERSION ${_pesto_polyhedral_version}
	DESCRIPTION "Polyhedral libraries built from pesto's pinned sources"
	LANGUAGES C CXX
)

option(PESTO_INSTALL "Generate the install rules" ${PROJECT_IS_TOP_LEVEL})
# Without GMP, isl uses imath (bundled with isl), osl and CLooG 64-bit integers, and the libraries
# that need GMP are left out (see doc/polyhedral.md).
option(PESTO_WITH_GMP "Build with GMP (OFF: imath and 64-bit integers, no GMP-only libraries)" ON)

# ##################################################################################################
# Which libraries
# ##################################################################################################

# The libraries of 'all', in dependency order, then the optional ones, which are built only when
# named (pesto does not use them), and what each one needs.
set(PESTO_POLYHEDRAL_ALL_LIBS
	piplib
	osl
	isl
	polylib
	candl
	clan
	cloog
	pluto
	barvinok
	trahrhe
)
set(PESTO_POLYHEDRAL_OPTIONAL_LIBS clay chlore)
# The libraries that cannot be built without GMP.
set(PESTO_POLYHEDRAL_GMP_LIBS polylib pluto barvinok trahrhe)
set(_pesto_known_libs ${PESTO_POLYHEDRAL_ALL_LIBS} ${PESTO_POLYHEDRAL_OPTIONAL_LIBS})
# cmake-format: off
set(_pesto_needs_piplib   "")
set(_pesto_needs_osl      "")
set(_pesto_needs_isl      "")
set(_pesto_needs_polylib  "")
set(_pesto_needs_candl    osl piplib)
set(_pesto_needs_clan     osl)
set(_pesto_needs_cloog    isl osl)
set(_pesto_needs_pluto    isl osl candl piplib)
set(_pesto_needs_barvinok isl polylib)
set(_pesto_needs_trahrhe  barvinok)
set(_pesto_needs_clay     osl)
set(_pesto_needs_chlore   osl clay cloog)
# cmake-format: on

# Default selection: everything, unless pesto (not top-level) said what it needs.
if(NOT DEFINED PESTO_POLYHEDRAL_LIBS_DEFAULT)
	set(PESTO_POLYHEDRAL_LIBS_DEFAULT all)
endif()
set(PESTO_POLYHEDRAL_LIBS
	"${PESTO_POLYHEDRAL_LIBS_DEFAULT}"
	CACHE STRING
		  "Polyhedral libraries to build: 'all', a list, or both (their dependencies are added)"
)

# The fetch and build helpers (and PESTO_POLYHEDRAL_SYSTEM_CAPABLE, from system.cmake).
include(${CMAKE_CURRENT_LIST_DIR}/cmake/fetch.cmake)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR}/cmake)

foreach(lib IN LISTS PESTO_POLYHEDRAL_SYSTEM_CAPABLE)
	string(TOUPPER ${lib} upper)
	option(PESTO_USE_SYSTEM_${upper} "Use the system ${lib} instead of building the pinned one" OFF)
endforeach()

# iscc, barvinok's calculator, is a tool for the TPZ tiling scripts and tests, not a library. It is
# built along with barvinok (from its pins), but does not select it.
if(NOT DEFINED PESTO_BUILD_ISCC_DEFAULT)
	set(PESTO_BUILD_ISCC_DEFAULT ${PROJECT_IS_TOP_LEVEL})
endif()
option(PESTO_BUILD_ISCC "Build iscc, barvinok's calculator, when barvinok is built"
	   ${PESTO_BUILD_ISCC_DEFAULT}
)

# The selection: the requested libraries ('all' among them stands for PESTO_POLYHEDRAL_ALL_LIBS, so
# that 'all;clay' adds an optional one), those of PESTO_POLYHEDRAL_REQUIRED (set by pesto), and
# everything they need.
set(_pesto_all ${PESTO_POLYHEDRAL_ALL_LIBS})
if(NOT PESTO_WITH_GMP)
	list(REMOVE_ITEM _pesto_all ${PESTO_POLYHEDRAL_GMP_LIBS})
endif()
set(_pesto_wanted ${PESTO_POLYHEDRAL_LIBS} ${PESTO_POLYHEDRAL_REQUIRED})
list(TRANSFORM _pesto_wanted REPLACE "^all$" "${_pesto_all}")
foreach(lib IN LISTS _pesto_wanted)
	if(NOT lib IN_LIST _pesto_known_libs)
		message(
			FATAL_ERROR
				"PESTO_POLYHEDRAL_LIBS: unknown library '${lib}' (known: all ${_pesto_known_libs})"
		)
	endif()
endforeach()
set(_pesto_closure "")
while(_pesto_wanted)
	list(POP_FRONT _pesto_wanted lib)
	if(NOT lib IN_LIST _pesto_closure)
		list(APPEND _pesto_closure ${lib})
		list(APPEND _pesto_wanted ${_pesto_needs_${lib}})
	endif()
endwhile()
if(NOT PESTO_WITH_GMP)
	foreach(lib IN LISTS _pesto_closure)
		if(lib IN_LIST PESTO_POLYHEDRAL_GMP_LIBS)
			message(FATAL_ERROR "${lib} needs GMP: it cannot be built with PESTO_WITH_GMP=OFF")
		endif()
	endforeach()
	foreach(lib IN ITEMS osl cloog polylib barvinok)
		string(TOUPPER ${lib} upper)
		if(PESTO_USE_SYSTEM_${upper})
			message(FATAL_ERROR "PESTO_USE_SYSTEM_${upper}: a system ${lib} uses GMP, "
								"which PESTO_WITH_GMP=OFF leaves out"
			)
		endif()
	endforeach()
endif()
set(PESTO_POLYHEDRAL_BUILT_LIBS "")
foreach(lib IN LISTS _pesto_known_libs)
	if(lib IN_LIST _pesto_closure)
		list(APPEND PESTO_POLYHEDRAL_BUILT_LIBS ${lib})
	endif()
endforeach()
message(STATUS "Polyhedral libraries: ${PESTO_POLYHEDRAL_BUILT_LIBS}")

# The shared libraries: those of PESTO_POLYHEDRAL_SHARED and of PESTO_POLYHEDRAL_SHARED_REQUIRED
# (set by pesto) that are built, with everything they need, so that no library is both inside a
# shared one and linked statically next to it. trahrhe, built by its own project, stays static.
set(PESTO_POLYHEDRAL_SHARED
	""
	CACHE STRING "Polyhedral libraries to build as shared libraries (with those they need)"
)
set(_pesto_wanted ${PESTO_POLYHEDRAL_SHARED} ${PESTO_POLYHEDRAL_SHARED_REQUIRED})
set(PESTO_POLYHEDRAL_SHARED_LIBS "")
while(_pesto_wanted)
	list(POP_FRONT _pesto_wanted lib)
	if(lib STREQUAL "trahrhe")
		message(FATAL_ERROR "PESTO_POLYHEDRAL_SHARED: trahrhe cannot be built shared")
	endif()
	if(lib IN_LIST PESTO_POLYHEDRAL_BUILT_LIBS AND NOT lib IN_LIST PESTO_POLYHEDRAL_SHARED_LIBS)
		list(APPEND PESTO_POLYHEDRAL_SHARED_LIBS ${lib})
		list(APPEND _pesto_wanted ${_pesto_needs_${lib}})
	endif()
endwhile()
if(PESTO_POLYHEDRAL_SHARED_LIBS)
	message(STATUS "Polyhedral libraries built shared: ${PESTO_POLYHEDRAL_SHARED_LIBS}")
endif()

# ##################################################################################################
# The libraries
# ##################################################################################################

# Where iscc is written (pesto puts it in its own build/bin).
if(NOT DEFINED PESTO_ISCC_OUTPUT_DIRECTORY)
	set(PESTO_ISCC_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)
endif()

foreach(lib IN LISTS PESTO_POLYHEDRAL_BUILT_LIBS)
	if(NOT lib STREQUAL "trahrhe")
		pesto_add_dep(${lib})
	endif()
endforeach()

# trahrhe is built by its own CMake project: the library only (target trahrhe), against the barvinok
# above (barvinok::barvinok), position independent, without its install rules: it is installed
# below, as pesto::trahrhe of this package.
if("trahrhe" IN_LIST PESTO_POLYHEDRAL_BUILT_LIBS)
	block()
	set(BUILD_CLI OFF)
	set(TRAHRHE_BUILD_TESTS OFF)
	set(TRAHRHE_INSTALL OFF)
	set(CMAKE_POSITION_INDEPENDENT_CODE ON)
	pesto_add_cmake_dep(trahrhe)
	endblock()
	add_library(pesto::trahrhe ALIAS trahrhe)
	set_property(GLOBAL APPEND PROPERTY PESTO_POLYHEDRAL_TARGETS trahrhe)
	if(PESTO_INSTALL)
		FetchContent_GetProperties(
			trahrhe
			SOURCE_DIR _trahrhe_source_dir
			BINARY_DIR _trahrhe_binary_dir
		)
		install(
			DIRECTORY ${_trahrhe_source_dir}/include/ ${_trahrhe_binary_dir}/include/
			DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
			FILES_MATCHING
			PATTERN "*.h"
		)
	endif()
endif()

# For pesto's root project and for parent projects.
set(PESTO_POLYHEDRAL_BUILT_LIBS
	${PESTO_POLYHEDRAL_BUILT_LIBS}
	PARENT_SCOPE
)

# ##################################################################################################
# Installation: headers, static libraries and the CMake package pesto-polyhedral
# ##################################################################################################
if(NOT PESTO_INSTALL)
	return()
endif()

include(CMakePackageConfigHelpers)
set(PESTO_POLYHEDRAL_CMAKE_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/pesto-polyhedral)

get_property(_pesto_targets GLOBAL PROPERTY PESTO_POLYHEDRAL_TARGETS)
if(_pesto_targets)
	install(
		TARGETS ${_pesto_targets}
		EXPORT pesto-polyhedralTargets
		ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
		LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
		RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
	)
	install(
		EXPORT pesto-polyhedralTargets
		NAMESPACE pesto::
		DESTINATION ${PESTO_POLYHEDRAL_CMAKE_DIR}
	)
endif()

# Imported targets of the system copies, recreated by the package.
get_property(_pesto_system_definitions GLOBAL PROPERTY PESTO_POLYHEDRAL_SYSTEM_DEFINITIONS)
file(
	CONFIGURE
	OUTPUT
	${PROJECT_BINARY_DIR}/pesto-polyhedral-system.cmake
	CONTENT
	"# System copies of the polyhedral libraries (PESTO_USE_SYSTEM_<LIB>).\n${_pesto_system_definitions}"
)

# What the package must find again: GMP always, Threads for PolyLib, NTL (and cddlib) for barvinok.
set(PESTO_POLYHEDRAL_NEEDS_THREADS OFF)
if("polylib" IN_LIST PESTO_POLYHEDRAL_BUILT_LIBS)
	set(PESTO_POLYHEDRAL_NEEDS_THREADS ON)
endif()
set(PESTO_POLYHEDRAL_NEEDS_NTL OFF)
if("barvinok" IN_LIST PESTO_POLYHEDRAL_BUILT_LIBS)
	set(PESTO_POLYHEDRAL_NEEDS_NTL ON)
endif()
get_property(PESTO_POLYHEDRAL_NEEDS_CDDLIB GLOBAL PROPERTY PESTO_BARVINOK_HAVE_CDDLIB)
if(NOT PESTO_POLYHEDRAL_NEEDS_CDDLIB)
	set(PESTO_POLYHEDRAL_NEEDS_CDDLIB OFF)
endif()

configure_package_config_file(
	${CMAKE_CURRENT_LIST_DIR}/cmake/pesto-polyhedralConfig.cmake.in
	${PROJECT_BINARY_DIR}/pesto-polyhedralConfig.cmake
	INSTALL_DESTINATION ${PESTO_POLYHEDRAL_CMAKE_DIR}
)
write_basic_package_version_file(
	${PROJECT_BINARY_DIR}/pesto-polyhedralConfigVersion.cmake COMPATIBILITY SameMajorVersion
)
install(
	FILES ${PROJECT_BINARY_DIR}/pesto-polyhedralConfig.cmake
		  ${PROJECT_BINARY_DIR}/pesto-polyhedralConfigVersion.cmake
		  ${PROJECT_BINARY_DIR}/pesto-polyhedral-system.cmake
		  ${CMAKE_CURRENT_LIST_DIR}/cmake/FindNTL.cmake
	DESTINATION ${PESTO_POLYHEDRAL_CMAKE_DIR}
)
