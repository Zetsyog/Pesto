#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# Build settings shared by the third-party libraries of polyhedral/<name>/.
#
# Every library <name> is the target pesto_<name>, exported and aliased as pesto::<name>, so that it
# cannot clash with a consumer's own isl, osl, ... targets. Other libraries link it as
# pesto::<name>, which is also the name of the imported target of a system copy (system.cmake).

include_guard(GLOBAL)

include(GNUInstallDirs)

find_package(PkgConfig REQUIRED)
if(NOT DEFINED PESTO_WITH_GMP OR PESTO_WITH_GMP)
	pkg_check_modules(GMP REQUIRED IMPORTED_TARGET GLOBAL gmp)
endif()

# pesto_dep_settings(<target>): build settings of a target built from third-party sources.
#
# The sources are old C (and C++) code: they get gnu17 instead of pesto's C23, no warnings, and the
# same optimisation in every build type. Their assertions stay on, as in their own builds. They are
# position independent, so that consumers can link them into shared libraries. pesto's sanitizer
# flags are per-target (cmake/compiler_checks.cmake) and do not apply here.
function(pesto_dep_settings target)
	set_target_properties(
		${target}
		PROPERTIES C_STANDARD 17
				   C_EXTENSIONS ON
				   CXX_STANDARD 17
				   CXX_EXTENSIONS ON
				   POSITION_INDEPENDENT_CODE ON
	)
	target_compile_options(${target} PRIVATE -w -O2 -fno-strict-aliasing -UNDEBUG)
endfunction()

# pesto_dep_library(<name> <sources>...): the library pesto_<name> (alias pesto::<name>) built from
# third-party sources: static, or shared when <name> is in PESTO_POLYHEDRAL_SHARED_LIBS (its version
# is pesto's: there is no ABI promise across releases). It is installed and exported when
# PESTO_INSTALL is ON.
function(pesto_dep_library name)
	set(target pesto_${name})
	if(name IN_LIST PESTO_POLYHEDRAL_SHARED_LIBS)
		add_library(${target} SHARED ${ARGN})
		set_target_properties(
			${target} PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION}
		)
	else()
		add_library(${target} STATIC ${ARGN})
	endif()
	add_library(pesto::${name} ALIAS ${target})
	set_target_properties(${target} PROPERTIES EXPORT_NAME ${name})
	pesto_dep_settings(${target})
	set_property(GLOBAL APPEND PROPERTY PESTO_POLYHEDRAL_TARGETS ${target})
endfunction()

# pesto_dep_public_headers(<name> <dir>... [EXCLUDE <file name>...]): the public include directories
# of pesto_<name>. Their *.h files, but those named after EXCLUDE, are installed under
# ${CMAKE_INSTALL_INCLUDEDIR} when PESTO_INSTALL is ON.
function(pesto_dep_public_headers name)
	cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "EXCLUDE")
	set(excluded "")
	foreach(file IN LISTS arg_EXCLUDE)
		list(APPEND excluded PATTERN ${file} EXCLUDE)
	endforeach()
	foreach(dir IN LISTS arg_UNPARSED_ARGUMENTS)
		target_include_directories(pesto_${name} PUBLIC $<BUILD_INTERFACE:${dir}>)
		if(PESTO_INSTALL)
			install(
				DIRECTORY ${dir}/
				DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
				FILES_MATCHING
				PATTERN "*.h" ${excluded}
			)
		endif()
	endforeach()
	target_include_directories(
		pesto_${name} PUBLIC $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
	)
endfunction()

# pesto_dep_sources(<outvar> <dir> <files>...): prefixes each file with <dir>/.
function(pesto_dep_sources outvar dir)
	list(TRANSFORM ARGN PREPEND "${dir}/")
	set(${outvar}
		${ARGN}
		PARENT_SCOPE
	)
endfunction()
