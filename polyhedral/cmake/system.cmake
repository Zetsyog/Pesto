#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# System copies of the libraries pesto pins from their upstream repositories
# (PESTO_USE_SYSTEM_<LIB>). The forks (pluto, trahrhe) have no such switch: their APIs differ from
# the upstream releases a system would provide. Neither does isl, which every other library must
# share.
#
# A system library becomes the imported target pesto::<name>, the name its users link, so nothing
# else changes. The installed CMake package recreates it from pesto-polyhedral-system.cmake.

include_guard(GLOBAL)

# The libraries that accept a system copy.
set(PESTO_POLYHEDRAL_SYSTEM_CAPABLE
	osl
	piplib
	candl
	clan
	cloog
	polylib
	barvinok
)

# What each of them is: a header to look for, library names, and what it links.
# cmake-format: off
set(_pesto_system_osl_HEADER       osl/osl.h)
set(_pesto_system_osl_NAMES        osl)
set(_pesto_system_osl_LINK         PkgConfig::GMP)
set(_pesto_system_piplib_HEADER    piplib/piplib64.h)
set(_pesto_system_piplib_NAMES     piplib_dp piplib64)
set(_pesto_system_piplib_LINK      "")
set(_pesto_system_candl_HEADER     candl/candl.h)
set(_pesto_system_candl_NAMES      candl)
set(_pesto_system_candl_LINK       pesto::osl pesto::piplib)
set(_pesto_system_clan_HEADER      clan/clan.h)
set(_pesto_system_clan_NAMES       clan)
set(_pesto_system_clan_LINK        pesto::osl)
set(_pesto_system_cloog_HEADER     cloog/isl/cloog.h)
set(_pesto_system_cloog_NAMES      cloog-isl)
set(_pesto_system_cloog_LINK       pesto::isl pesto::osl PkgConfig::GMP)
set(_pesto_system_polylib_HEADER   polylib/polylibgmp.h)
set(_pesto_system_polylib_NAMES    polylibgmp)
set(_pesto_system_polylib_LINK     PkgConfig::GMP Threads::Threads)
set(_pesto_system_barvinok_HEADER  barvinok/barvinok.h)
set(_pesto_system_barvinok_NAMES   barvinok)
set(_pesto_system_barvinok_LINK    pesto::isl pesto::polylib NTL::NTL PkgConfig::GMP)
# cmake-format: on

# pesto_system_dep(<name>): finds the system copy of <name> and makes it the imported target
# pesto::<name>. CMAKE_PREFIX_PATH, or PESTO_SYSTEM_<NAME>_INCLUDE_DIR/_LIBRARY, point to it.
function(pesto_system_dep name)
	string(TOUPPER ${name} upper)
	if(NOT name IN_LIST PESTO_POLYHEDRAL_SYSTEM_CAPABLE)
		message(FATAL_ERROR "${name} cannot use a system copy: pesto pins a fork of it")
	endif()
	find_path(PESTO_SYSTEM_${upper}_INCLUDE_DIR ${_pesto_system_${name}_HEADER})
	find_library(PESTO_SYSTEM_${upper}_LIBRARY NAMES ${_pesto_system_${name}_NAMES})
	if(NOT PESTO_SYSTEM_${upper}_INCLUDE_DIR OR NOT PESTO_SYSTEM_${upper}_LIBRARY)
		message(
			FATAL_ERROR
				"PESTO_USE_SYSTEM_${upper} is ON but ${name} was not found "
				"(${_pesto_system_${name}_HEADER}, lib${_pesto_system_${name}_NAMES}). Set "
				"CMAKE_PREFIX_PATH, or PESTO_SYSTEM_${upper}_INCLUDE_DIR and "
				"PESTO_SYSTEM_${upper}_LIBRARY."
		)
	endif()
	if(name STREQUAL "polylib")
		find_package(Threads REQUIRED)
	elseif(name STREQUAL "barvinok")
		find_package(NTL REQUIRED)
	endif()
	message(STATUS "${name}: using the system copy ${PESTO_SYSTEM_${upper}_LIBRARY}")

	# The same definition serves the build and the installed package.
	set(definition
		"if(NOT TARGET pesto::${name})
	add_library(pesto::${name} UNKNOWN IMPORTED GLOBAL)
	set_target_properties(
		pesto::${name}
		PROPERTIES IMPORTED_LOCATION \"${PESTO_SYSTEM_${upper}_LIBRARY}\"
				   INTERFACE_INCLUDE_DIRECTORIES \"${PESTO_SYSTEM_${upper}_INCLUDE_DIR}\"
				   INTERFACE_LINK_LIBRARIES \"${_pesto_system_${name}_LINK}\"
	)
endif()
"
	)
	cmake_language(EVAL CODE "${definition}")
	# the name trahrhe's own CMake project links to
	if(name STREQUAL "barvinok")
		add_library(barvinok::barvinok ALIAS pesto::barvinok)
	endif()
	set_property(GLOBAL APPEND_STRING PROPERTY PESTO_POLYHEDRAL_SYSTEM_DEFINITIONS "${definition}")
endfunction()
