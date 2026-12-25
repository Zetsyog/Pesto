#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#

# ##################################################################################################
# libpesto
# ##################################################################################################

# The core: always built, with isl and osl only.
set(PESTO_SOURCES
	src/ParamConstraint.cpp
	src/PassManager.cpp
	src/byproduct/HeaderFile.cpp
	src/byproduct/OutputSourceFile.cpp
	src/byproduct/SideSourceFile.cpp
	src/ir/IslIR.cpp
	src/ir/OpenScopIR.cpp
	src/ir/OslIsl.cpp
	src/ir/osl_isl_relation.cpp
	src/ir/dependences.cpp
	src/ir/schedule_tree.cpp
	src/log/logging.cpp
	src/pass/Pass.cpp
	src/pipeline/IPassBuilder.cpp
	src/pipeline/PassManagerBuilder.cpp
	src/pipeline/load.cpp
	src/source.cpp
	src/support/isl.c
	src/support/osl.c
	src/util/Process.cpp
)
# Every public header, less those of the parts left out below.
file(
	GLOB_RECURSE PESTO_PUBLIC_HEADERS
	RELATIVE ${PESTO_SOURCE_HEADER_DIR}
	CONFIGURE_DEPENDS ${PESTO_SOURCE_HEADER_DIR}/pesto/*.hpp ${PESTO_SOURCE_HEADER_DIR}/pesto/*.h
)

# ##################################################################################################
# Optional parts (see doc/cmake.md)
# ##################################################################################################

# What config.hpp defines, the uuids of the passes built, and "<uuid>|<switches to turn on>" for the
# passes left out.
set(PESTO_CONFIG_DEFINES "")
set(PESTO_BUILT_PASSES "")
set(PESTO_MISSING_PASSES "")
foreach(lib IN LISTS PESTO_OPTIONAL_LIBS)
	string(TOUPPER ${lib} upper)
	if(PESTO_WITH_${upper})
		string(APPEND PESTO_CONFIG_DEFINES "#define PESTO_HAS_${upper} 1\n")
	else()
		string(APPEND PESTO_CONFIG_DEFINES "#define PESTO_HAS_${upper} 0\n")
	endif()
endforeach()
if(PESTO_WITH_GMP)
	string(APPEND PESTO_CONFIG_DEFINES "#define PESTO_HAS_GMP 1\n")
else()
	string(APPEND PESTO_CONFIG_DEFINES "#define PESTO_HAS_GMP 0\n")
endif()
if(PESTO_BUILD_PASSES)
	string(APPEND PESTO_CONFIG_DEFINES "#define PESTO_HAS_PASSES 1\n")
else()
	string(APPEND PESTO_CONFIG_DEFINES "#define PESTO_HAS_PASSES 0\n")
endif()

# pesto_lib_part(<name> [PASS <uuid>] [REQUIRES <lib>...] SOURCES <source>... [HEADERS <header>...])
#
# A part of libpesto built only when PESTO_WITH_<LIB> is on for every <lib> it requires (one of
# PESTO_OPTIONAL_LIBS), and PESTO_BUILD_PASSES too for a pass. A pass named <name> gives the
# config.hpp macro PESTO_HAS_PASS_<NAME>; the other parts are covered by PESTO_HAS_<LIB>. A source
# shared by several parts is compiled once. HEADERS are relative to lib/include: those of a part
# left out are not installed.
function(pesto_lib_part name)
	cmake_parse_arguments(PARSE_ARGV 1 arg "" "PASS" "REQUIRES;SOURCES;HEADERS")
	set(missing "")
	foreach(lib IN LISTS arg_REQUIRES)
		if(NOT lib IN_LIST PESTO_OPTIONAL_LIBS)
			message(FATAL_ERROR "pesto_lib_part(${name}): unknown library '${lib}'")
		endif()
		string(TOUPPER ${lib} upper)
		if(NOT PESTO_WITH_${upper})
			list(APPEND missing PESTO_WITH_${upper})
		endif()
	endforeach()
	if(DEFINED arg_PASS AND NOT PESTO_BUILD_PASSES)
		list(PREPEND missing PESTO_BUILD_PASSES)
	endif()
	if(missing)
		list(REMOVE_ITEM PESTO_PUBLIC_HEADERS ${arg_HEADERS})
		if(DEFINED arg_PASS)
			string(APPEND PESTO_CONFIG_DEFINES "#define PESTO_HAS_PASS_${name} 0\n")
			list(TRANSFORM missing APPEND "=ON")
			list(JOIN missing " " missing)
			list(APPEND PESTO_MISSING_PASSES "${arg_PASS}|${missing}")
		endif()
	else()
		list(APPEND PESTO_SOURCES ${arg_SOURCES})
		list(REMOVE_DUPLICATES PESTO_SOURCES)
		if(DEFINED arg_PASS)
			string(APPEND PESTO_CONFIG_DEFINES "#define PESTO_HAS_PASS_${name} 1\n")
			list(APPEND PESTO_BUILT_PASSES ${arg_PASS})
		endif()
	endif()
	foreach(var IN ITEMS PESTO_CONFIG_DEFINES PESTO_PUBLIC_HEADERS PESTO_SOURCES PESTO_BUILT_PASSES
						 PESTO_MISSING_PASSES
	)
		set(${var}
			"${${var}}"
			PARENT_SCOPE
		)
	endforeach()
endfunction()

# Libraries, beside the passes
pesto_lib_part(
	CLAST
	REQUIRES
	cloog
	SOURCES
	src/ir/ClastIR.cpp
	src/support/clast.c
	HEADERS
	pesto/ir/ClastIR.hpp
	pesto/support/clast.h
)
pesto_lib_part(
	PLUTO_WRAPPER
	REQUIRES
	pluto
	SOURCES
	src/PlutoWrapper.cpp
	HEADERS
	pesto/PlutoWrapper.hpp
)

# Passes with no optional library
pesto_lib_part(
	DUMP_OSL
	PASS
	dump-osl
	SOURCES
	src/pass/DumpOslPass.cpp
	src/pipeline/DumpOslPB.cpp
	HEADERS
	pesto/pass/DumpOslPass.hpp
)
pesto_lib_part(
	PARAM_CONTEXT
	PASS
	param-context
	SOURCES
	src/pass/ParamContextPass.cpp
	src/pipeline/ParamContextPB.cpp
	HEADERS
	pesto/pass/ParamContextPass.hpp
)
pesto_lib_part(
	SKEW
	PASS
	skew
	SOURCES
	src/pass/SkewPass.cpp
	src/pass/SkewTransform.cpp
	src/pipeline/SkewPB.cpp
	HEADERS
	pesto/pass/SkewPass.hpp
	pesto/pass/SkewTransform.hpp
)
pesto_lib_part(
	TO_ISL
	PASS
	to-isl
	SOURCES
	src/pass/ToIslPass.cpp
	src/pipeline/ToIslPB.cpp
	HEADERS
	pesto/pass/ToIslPass.hpp
)
pesto_lib_part(
	TO_OPENSCOP
	PASS
	to-openscop
	SOURCES
	src/pass/ToOpenScopPass.cpp
	src/pipeline/ToOpenScopPB.cpp
	HEADERS
	pesto/pass/ToOpenScopPass.hpp
)
# Passes with optional libraries. Every clast pass derives from GenClastPass.
set(_pesto_gen_clast src/ir/ClastIR.cpp src/support/clast.c src/pass/GenClastPass.cpp
					 src/pipeline/GenClastPB.cpp
)
pesto_lib_part(
	MATCH_CRITERIA
	PASS
	match
	REQUIRES
	muparser
	SOURCES
	src/pass/MatchCriteriaPass.cpp
	src/pipeline/MatchCriteriaPB.cpp
	HEADERS
	pesto/pass/MatchCriteriaPass.hpp
)
pesto_lib_part(
	GEN_CLAST
	PASS
	codegen-clast
	REQUIRES
	cloog
	SOURCES
	${_pesto_gen_clast}
	HEADERS
	pesto/pass/GenClastPass.hpp
)
pesto_lib_part(
	CLOOG_CODEGEN
	PASS
	codegen-cloog
	REQUIRES
	cloog
	SOURCES
	${_pesto_gen_clast}
	src/pass/CloogCodegenPass.cpp
	src/pipeline/CloogCodegenPB.cpp
	HEADERS
	pesto/pass/CloogCodegenPass.hpp
)
pesto_lib_part(
	CUSTOM_VEC_PRAGMA
	PASS
	clast-custom-vec-pragma
	REQUIRES
	cloog
	SOURCES
	${_pesto_gen_clast}
	src/pass/CustomVecPragmaPass.cpp
	src/pipeline/CustomVecPragmaPB.cpp
	HEADERS
	pesto/pass/CustomVecPragmaPass.hpp
)
pesto_lib_part(
	PLUTO
	PASS
	pluto
	REQUIRES
	pluto
	cloog
	SOURCES
	src/PlutoWrapper.cpp
	src/pass/PlutoPass.cpp
	src/pipeline/PlutoPB.cpp
	HEADERS
	pesto/pass/PlutoPass.hpp
)
pesto_lib_part(
	PARAM_TILING
	PASS
	param-tiling
	REQUIRES
	trahrhe
	cloog
	SOURCES
	${_pesto_gen_clast}
	src/pass/ParamTilingPass.cpp
	src/pipeline/ParamTilingPB.cpp
	src/ptile/ParamTilingCodegen.cpp
	HEADERS
	pesto/pass/ParamTilingPass.hpp
)
pesto_lib_part(
	TPZ_TILING
	PASS
	isl-tpz-tiling
	REQUIRES
	trahrhe
	cloog
	SOURCES
	${_pesto_gen_clast}
	src/pass/TpzTilingPass.cpp
	src/pipeline/TpzTilingPB.cpp
	src/ptile/ParamTilingCodegen.cpp
	HEADERS
	pesto/pass/TpzTilingPass.hpp
)

if(PESTO_MISSING_PASSES)
	set(_pesto_left_out ${PESTO_MISSING_PASSES})
	list(TRANSFORM _pesto_left_out REPLACE "\\|.*" "")
	message(STATUS "Passes left out: ${_pesto_left_out}")
endif()
message(STATUS "Passes: ${PESTO_BUILT_PASSES}")
# For the install rules, the tests and the CMake package.
set(PESTO_PUBLIC_HEADERS
	${PESTO_PUBLIC_HEADERS} pesto/config.hpp pesto/version.hpp
	PARENT_SCOPE
)
set(PESTO_BUILT_PASSES
	${PESTO_BUILT_PASSES}
	PARENT_SCOPE
)
set(PESTO_MISSING_PASSES
	${PESTO_MISSING_PASSES}
	PARENT_SCOPE
)

# missing_passes.inc: { uuid, switches } of every pass left out, for the error of a pipeline that
# names one (PassManagerBuilder.cpp).
set(_pesto_missing_inc "")
foreach(entry IN LISTS PESTO_MISSING_PASSES)
	string(REPLACE "|" ";" entry "${entry}")
	list(GET entry 0 uuid)
	list(GET entry 1 switches)
	string(APPEND _pesto_missing_inc "{\"${uuid}\", \"${switches}\"},\n")
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/missing_passes.inc CONTENT
	 "${_pesto_missing_inc}"
)

add_library(pesto STATIC ${PESTO_SOURCES})
add_library(pesto::pesto ALIAS pesto)
# The installed headers use C++23: consumers of pesto::pesto get it too.
target_compile_features(pesto PUBLIC cxx_std_23)

configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/src/version.hpp.in # input template file
	${PESTO_BINARY_HEADER_DIR}/pesto/version.hpp # output file
)
configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/src/config.hpp.in ${PESTO_BINARY_HEADER_DIR}/pesto/config.hpp @ONLY
)

# The runtime schedule header copied into generated code (export/schedule.h) is compiled into pesto
# as the string PESTO_SCHEDULE_TEMPLATE, so that an installed pesto needs no data files.
set(PESTO_SCHEDULE_TEMPLATE_FILE ${CMAKE_CURRENT_SOURCE_DIR}/export/schedule.h)
file(READ ${PESTO_SCHEDULE_TEMPLATE_FILE} PESTO_SCHEDULE_TEMPLATE)
if(PESTO_SCHEDULE_TEMPLATE MATCHES "\\)pesto_schedule\"")
	message(FATAL_ERROR "${PESTO_SCHEDULE_TEMPLATE_FILE} contains the raw string delimiter")
endif()
configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/src/schedule_template.inc.in
	${CMAKE_CURRENT_BINARY_DIR}/schedule_template.inc @ONLY
)
set_property(
	DIRECTORY
	APPEND
	PROPERTY CMAKE_CONFIGURE_DEPENDS ${PESTO_SCHEDULE_TEMPLATE_FILE}
)

target_include_directories(
	pesto
	PUBLIC $<BUILD_INTERFACE:${PESTO_SOURCE_HEADER_DIR}>
		   $<BUILD_INTERFACE:${PESTO_BINARY_HEADER_DIR}>
		   $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
# Private headers (not installed, not part of the API): lib/src, and the generated
# schedule_template.inc.
target_include_directories(
	pesto PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_BINARY_DIR}
)
# PolyLib is not used by libpesto's code yet: it is linked, when trahrhe brings it, so that every
# pesto user (passes, consumers of the package) can rely on it (see doc/polyhedral.md).
target_link_libraries(pesto PUBLIC spdlog::spdlog pesto::isl pesto::osl)
if(PESTO_WITH_GMP)
	target_link_libraries(pesto PUBLIC PkgConfig::GMP)
endif()
if(PESTO_WITH_CLOOG)
	target_link_libraries(pesto PUBLIC pesto::cloog)
endif()
if(PESTO_WITH_PLUTO)
	target_link_libraries(pesto PUBLIC pesto::pluto)
endif()
if(PESTO_WITH_TRAHRHE)
	target_link_libraries(pesto PUBLIC pesto::trahrhe pesto::polylib)
endif()
# nlohmann_json (header-only) reads the pipeline configurations, clan the C sources and muparser the
# match criteria: none appears in the installed headers.
target_link_libraries(pesto PRIVATE $<BUILD_INTERFACE:nlohmann_json::nlohmann_json>)
if(PESTO_WITH_CLAN)
	target_link_libraries(pesto PRIVATE pesto::clan)
endif()
if(PESTO_WITH_MUPARSER)
	target_link_libraries(pesto PRIVATE muparser::muparser)
endif()
