#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# libpluto only (no polycc / pluto tool). It does not use PolyLib, GLPK, Gurobi or OpenMP.

set(src ${PESTO_DEP_SOURCE_DIR})
set(bin ${CMAKE_CURRENT_BINARY_DIR})

string(SUBSTRING "${PESTO_DEP_pluto_TAG}" 0 7 PLUTO_GIT_HEAD)
file(CONFIGURE OUTPUT ${bin}/version.h CONTENT "#define PLUTO_VERSION \"${PLUTO_GIT_HEAD}\"\n")

# cmake-format: off
pesto_dep_sources(sources ${src}/lib
	constraints.c constraints_isl.c ddg.c framework.cpp framework-dfp.c gurobi-plugin.c
	isl_support.c iss.c libpluto_dummy.c math_support.c osl_pluto.c pluto.c plutolib.c
	polyloop.c post_transform.c program.cpp tile.c tile_size_selection_model.cpp transforms.c
)
# cmake-format: on
pesto_dep_library(pluto ${sources})
target_compile_definitions(pesto_pluto PRIVATE LIB_PLUTO SCOPLIB_INT_T_IS_LONGLONG CLOOG_INT_GMP)
pesto_dep_public_headers(pluto ${src}/include)
target_include_directories(pesto_pluto PRIVATE ${bin} ${src}/lib)
target_link_libraries(pesto_pluto PUBLIC pesto::isl pesto::osl pesto::candl pesto::piplib m)
