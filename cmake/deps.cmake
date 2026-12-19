#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# Pinned sources of every third-party dependency fetched at configure time.
#
# The pins live in cmake/deps.json, read by polyhedral/cmake/pins.cmake (and by flake.nix). The
# polyhedral libraries are built by the polyhedral/ project (see doc/polyhedral.md). The C++
# libraries (json, muparser, spdlog, googletest) are built by their own CMake projects
# (cmake/<dep>.cmake). When a vendored archive ${PESTO_VENDOR_DIR}/<name>.tar.gz exists (release
# source tarballs ship them, see utilities/release/vendor_deps.sh) it is used instead of the
# network.
#
# Script mode, used by the release scripts, prints one "name|url|rev" line per dep (rev is empty for
# archive downloads), except the deps marked "noVendor", which release tarballs never ship:
#
# ~~~
# cmake -DPESTO_DEPS_LIST=ON -P cmake/deps.cmake
# ~~~
#
# Test-only benchmark sources (test/regression/benchmarks.cmake) are not listed here: they are not
# needed to build pesto.

include(${CMAKE_CURRENT_LIST_DIR}/../polyhedral/cmake/pins.cmake)

if(CMAKE_SCRIPT_MODE_FILE)
	if(PESTO_DEPS_LIST)
		foreach(dep IN LISTS PESTO_DEPS)
			if(PESTO_DEP_${dep}_NO_VENDOR)
				continue()
			elseif(PESTO_DEP_${dep}_GIT)
				set(_line "${dep}|${PESTO_DEP_${dep}_GIT}|${PESTO_DEP_${dep}_TAG}")
			else()
				set(_line "${dep}|${PESTO_DEP_${dep}_URL}|")
			endif()
			execute_process(COMMAND ${CMAKE_COMMAND} -E echo "${_line}")
		endforeach()
	endif()
	return()
endif()

include(${CMAKE_CURRENT_LIST_DIR}/../polyhedral/cmake/fetch.cmake)
