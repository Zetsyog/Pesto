#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# Downloading the pinned sources (pins.cmake) and building them.
#
# The sources are downloaded unchanged with FetchContent. The polyhedral libraries are built by
# pesto's own CMake definitions in polyhedral/<name>/, added by pesto_add_dep(), except trahrhe, a
# CMake project added as a subproject by pesto_add_cmake_dep(). When a vendored archive
# ${PESTO_VENDOR_DIR}/<name>.tar.gz exists (release source tarballs ship them, see
# utilities/release/vendor_deps.sh) it is used instead of the network. Git submodules of the
# dependencies are never fetched.

include_guard(GLOBAL)

include(FetchContent)
include(${CMAKE_CURRENT_LIST_DIR}/pins.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/common.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/system.cmake)

cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH _pesto_polyhedral_dir)
cmake_path(GET _pesto_polyhedral_dir PARENT_PATH _pesto_root_dir)
set(PESTO_VENDOR_DIR
	"${_pesto_root_dir}/vendor"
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
	set(${outvar}
		"${_args}"
		PARENT_SCOPE
	)
endfunction()

# pesto_add_dep(<name>): the polyhedral library <name> as pesto::<name>. With
# PESTO_USE_SYSTEM_<NAME>, the system copy (system.cmake). Otherwise, downloads its pinned sources
# and builds them with polyhedral/<name>/CMakeLists.txt, which finds them in PESTO_DEP_SOURCE_DIR.
function(pesto_add_dep name)
	string(TOUPPER ${name} upper)
	if(PESTO_USE_SYSTEM_${upper})
		pesto_system_dep(${name})
		return()
	endif()
	message(STATUS "Fetching ${name}")
	pesto_dep_source_args(${name} _src)
	# SOURCE_SUBDIR points nowhere: the upstream build files are never used. GIT_SUBMODULES ""
	# (inline: an empty element would not survive a list variable) skips the submodules, which only
	# bundle other dependencies pesto builds itself. CMake < 3.30 drops that empty argument in its
	# ExternalProject sub-build (no CMP0168), so the submodules are cloned anyway, but not used.
	FetchContent_Declare(
		${name}
		${_src}
		GIT_SUBMODULES "" SOURCE_SUBDIR pesto-do-not-build
	)
	FetchContent_MakeAvailable(${name})
	FetchContent_GetProperties(${name} SOURCE_DIR PESTO_DEP_SOURCE_DIR)
	cmake_path(GET CMAKE_CURRENT_FUNCTION_LIST_DIR PARENT_PATH polyhedral_dir)
	add_subdirectory(${polyhedral_dir}/${name} ${CMAKE_CURRENT_BINARY_DIR}/${name})
endfunction()

# pesto_add_cmake_dep(<name>): downloads the pinned sources of <name> and builds them with their own
# CMake project, as a subproject. Set the project's options as normal variables before calling it.
# Not EXCLUDE_FROM_ALL: its library is installed with the others (PESTO_INSTALL).
function(pesto_add_cmake_dep name)
	message(STATUS "Fetching ${name}")
	pesto_dep_source_args(${name} _src)
	FetchContent_Declare(
		${name}
		${_src}
		GIT_SUBMODULES ""
	)
	FetchContent_MakeAvailable(${name})
endfunction()
