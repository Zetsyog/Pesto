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
	src/atile/TpzMaxCut.cpp
	src/byproduct/HeaderFile.cpp
	src/byproduct/OutputSourceFile.cpp
	src/byproduct/SideSourceFile.cpp
	src/codegen/ParamTiling.cpp
	src/ir/OpenScopIR.cpp
	src/ir/ClastIR.cpp
	src/ir/Isl2Scop.cpp
	src/ir/Scop2Isl.cpp
	src/clast_support.c
	src/isl_support.c
	src/osl_support.c
	src/logging/Logging.cpp
	src/pass/CloogCodegen.cpp
	src/pass/CustomVecPragma.cpp
	src/pass/DumpOsl.cpp
	src/pass/GenClast.cpp
	src/pass/MatchCriteria.cpp
	src/pass/ParamContext.cpp
	src/pass/ParamTiling.cpp
	src/pass/Pass.cpp
	src/pass/Pluto.cpp
	src/pass/TpzTiling.cpp
	src/pass/SkewTransform.cpp
	src/pass/SkewPass.cpp
)

add_library(pesto STATIC ${PESTO_SOURCES})
add_library(pesto::pesto ALIAS pesto)

configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/src/config.h.in # input template file
	${PESTO_BINARY_HEADER_DIR}/pesto/config.h # output file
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
target_include_directories(pesto PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
# PolyLib is not used by libpesto's code yet: it is linked so that every pesto user (passes,
# consumers of the package) can rely on it (see doc/polyhedral.md).
target_link_libraries(
	pesto
	PUBLIC muparser::muparser
		   spdlog::spdlog
		   pesto::isl
		   pesto::osl
		   pesto::pluto
		   pesto::cloog
		   pesto::trahrhe
		   pesto::polylib
		   PkgConfig::GMP
)
