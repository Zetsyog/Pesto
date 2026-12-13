#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#

# muparser (target muparser::muparser): a static library, without OpenMP, samples or tests. Its
# options are normal variables set in a block, so that the cache of a parent project (its
# BUILD_SHARED_LIBS or BUILD_TESTING) is left alone. It is installed with pesto (PESTO_INSTALL):
# libpesto's public headers include it. Otherwise it is EXCLUDE_FROM_ALL, which also drops its
# install rules.
message(STATUS "Fetching muparser")

pesto_dep_source_args(muparser _muparser_src)
set(_muparser_exclude EXCLUDE_FROM_ALL)
if(PESTO_INSTALL)
	set(_muparser_exclude "")
endif()
FetchContent_Declare(
	muparser #
	DOWNLOAD_EXTRACT_TIMESTAMP true #
	${_muparser_exclude} ${_muparser_src}
)
block()
set(ENABLE_SAMPLES OFF)
set(ENABLE_OPENMP OFF)
set(BUILD_SHARED_LIBS OFF)
set(BUILD_TESTING OFF)
FetchContent_MakeAvailable(muparser)
endblock()
