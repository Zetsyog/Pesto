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

set(PESTO_SOURCES
	src/ParamConstraint.cpp
	src/PassManager.cpp
	src/PlutoWrapper.cpp
	src/byproduct/HeaderFile.cpp
	src/byproduct/OutputSourceFile.cpp
	src/byproduct/SideSourceFile.cpp
	src/ir/ClastIR.cpp
	src/ir/IslIR.cpp
	src/ir/OpenScopIR.cpp
	src/ir/OslIsl.cpp
	src/ir/osl_isl_relation.cpp
	src/ir/dependences.cpp
	src/ir/schedule_tree.cpp
	src/log/logging.cpp
	src/pass/CloogCodegenPass.cpp
	src/pass/CustomVecPragmaPass.cpp
	src/pass/DumpOslPass.cpp
	src/pass/GenClastPass.cpp
	src/pass/MatchCriteriaPass.cpp
	src/pass/ParamContextPass.cpp
	src/pass/ParamTilingPass.cpp
	src/pass/Pass.cpp
	src/pass/PlutoPass.cpp
	src/pass/SkewPass.cpp
	src/pass/SkewTransform.cpp
	src/pass/ToIslPass.cpp
	src/pass/ToOpenScopPass.cpp
	src/pass/TpzTilingPass.cpp
	src/pipeline/CloogCodegenPB.cpp
	src/pipeline/CustomVecPragmaPB.cpp
	src/pipeline/DumpOslPB.cpp
	src/pipeline/GenClastPB.cpp
	src/pipeline/IPassBuilder.cpp
	src/pipeline/MatchCriteriaPB.cpp
	src/pipeline/ParamContextPB.cpp
	src/pipeline/ParamTilingPB.cpp
	src/pipeline/PassManagerBuilder.cpp
	src/pipeline/PlutoPB.cpp
	src/pipeline/SkewPB.cpp
	src/pipeline/ToIslPB.cpp
	src/pipeline/ToOpenScopPB.cpp
	src/pipeline/TpzTilingPB.cpp
	src/pipeline/load.cpp
	src/ptile/ParamTilingCodegen.cpp
	src/source.cpp
	src/support/clast.c
	src/support/isl.c
	src/support/osl.c
	src/util/Process.cpp
)

add_library(pesto STATIC ${PESTO_SOURCES})
add_library(pesto::pesto ALIAS pesto)
# The installed headers use C++23: consumers of pesto::pesto get it too.
target_compile_features(pesto PUBLIC cxx_std_23)

configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/src/version.hpp.in # input template file
	${PESTO_BINARY_HEADER_DIR}/pesto/version.hpp # output file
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
# PolyLib is not used by libpesto's code yet: it is linked so that every pesto user (passes,
# consumers of the package) can rely on it (see doc/polyhedral.md).
target_link_libraries(
	pesto
	PUBLIC spdlog::spdlog
		   pesto::isl
		   pesto::osl
		   pesto::pluto
		   pesto::cloog
		   pesto::trahrhe
		   pesto::polylib
		   PkgConfig::GMP
)
# nlohmann_json (header-only) reads the pipeline configurations, clan the C sources and muparser the
# match criteria: none appears in the installed headers.
target_link_libraries(
	pesto PRIVATE muparser::muparser pesto::clan $<BUILD_INTERFACE:nlohmann_json::nlohmann_json>
)
