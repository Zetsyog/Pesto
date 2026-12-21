#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# The pinned sources of every dependency, read from cmake/deps.json (which flake.nix also reads):
# one entry per dependency, with either "git" + "rev" or "url", and the Nix hash of the sources
# ("hash", unused by CMake). Bump a pin with utilities/update_dep.sh, which also recomputes the
# hash. Usable in script mode: cmake/deps.cmake includes it to list every pin.

include_guard(GLOBAL)

set(PESTO_DEPS "")

# pesto_dep(<name> GIT <url> TAG <rev> [NO_VENDOR]) or pesto_dep(<name> URL <url> [NO_VENDOR]),
# called for each entry of deps.json. NO_VENDOR ("noVendor": true) keeps the sources out of the
# vendored archives of release tarballs (their license does not allow redistribution): they are
# always fetched from the network.
function(pesto_dep name)
	cmake_parse_arguments(D "NO_VENDOR" "GIT;TAG;URL" "" ${ARGN})
	set(PESTO_DEPS
		${PESTO_DEPS} ${name}
		PARENT_SCOPE
	)
	set(PESTO_DEP_${name}_GIT
		"${D_GIT}"
		PARENT_SCOPE
	)
	set(PESTO_DEP_${name}_TAG
		"${D_TAG}"
		PARENT_SCOPE
	)
	set(PESTO_DEP_${name}_URL
		"${D_URL}"
		PARENT_SCOPE
	)
	set(PESTO_DEP_${name}_NO_VENDOR
		${D_NO_VENDOR}
		PARENT_SCOPE
	)
endfunction()

cmake_path(ABSOLUTE_PATH CMAKE_CURRENT_LIST_DIR NORMALIZE OUTPUT_VARIABLE _pesto_pins_dir)
cmake_path(GET _pesto_pins_dir PARENT_PATH _pesto_pins_dir)
cmake_path(GET _pesto_pins_dir PARENT_PATH _pesto_pins_dir)
set(_deps_json_file "${_pesto_pins_dir}/cmake/deps.json")
file(READ "${_deps_json_file}" _deps_json)
if(NOT CMAKE_SCRIPT_MODE_FILE)
	set_property(
		DIRECTORY
		APPEND
		PROPERTY CMAKE_CONFIGURE_DEPENDS "${_deps_json_file}"
	)
endif()
string(JSON _deps_count LENGTH "${_deps_json}")
math(EXPR _deps_last "${_deps_count} - 1")
foreach(_i RANGE ${_deps_last})
	string(JSON _name MEMBER "${_deps_json}" ${_i})
	set(_args "")
	foreach(_key IN ITEMS git rev url)
		string(
			JSON
			_val
			ERROR_VARIABLE
			_err
			GET
			"${_deps_json}"
			${_name}
			${_key}
		)
		if(NOT _err)
			string(TOUPPER ${_key} _kw)
			if(_kw STREQUAL "REV")
				set(_kw TAG)
			endif()
			list(APPEND _args ${_kw} "${_val}")
		endif()
	endforeach()
	string(
		JSON
		_val
		ERROR_VARIABLE
		_err
		GET
		"${_deps_json}"
		${_name}
		noVendor
	)
	if(NOT _err AND _val)
		list(APPEND _args NO_VENDOR)
	endif()
	pesto_dep(${_name} ${_args})
endforeach()
