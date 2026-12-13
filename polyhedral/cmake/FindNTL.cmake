#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# FindNTL: the NTL library (barvinok needs it), as the imported target NTL::NTL.
#
# Sets NTL_FOUND, NTL_INCLUDE_DIRS and NTL_LIBRARIES. It is installed next to
# pesto-polyhedralConfig.cmake, which uses it when barvinok is part of the package.

find_library(
	NTL_LIBRARY
	NAMES ntl
	PATHS /usr/lib /usr/local/lib /opt/lib
	PATH_SUFFIXES lib
)
find_path(
	NTL_INCLUDE_DIR
	NAMES NTL/ZZ.h
	PATHS /usr/include /usr/local/include /opt/include
	PATH_SUFFIXES include
)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(NTL REQUIRED_VARS NTL_LIBRARY NTL_INCLUDE_DIR)

if(NTL_FOUND)
	set(NTL_LIBRARIES ${NTL_LIBRARY})
	set(NTL_INCLUDE_DIRS ${NTL_INCLUDE_DIR})
	if(NOT TARGET NTL::NTL)
		add_library(NTL::NTL UNKNOWN IMPORTED)
		set_target_properties(
			NTL::NTL PROPERTIES IMPORTED_LOCATION "${NTL_LIBRARY}" INTERFACE_INCLUDE_DIRECTORIES
																   "${NTL_INCLUDE_DIR}"
		)
	endif()
endif()

mark_as_advanced(NTL_LIBRARY NTL_INCLUDE_DIR)
