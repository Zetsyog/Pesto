#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# barvinok library and its iscc calculator, with NTL, zsolve and (when found) cddlib, without GLPK,
# TOPCOM and pet. iscc (PESTO_BUILD_ISCC) is written to ${PESTO_ISCC_OUTPUT_DIRECTORY}.

set(src ${PESTO_DEP_SOURCE_DIR})
set(bin ${CMAKE_CURRENT_BINARY_DIR})

include(CheckCXXSourceCompiles)
include(CMakePushCheckState)

find_package(NTL REQUIRED)

# cddlib is optional: barvinok then uses its own basis reduction and sign checks.
pkg_search_module(CDDLIB IMPORTED_TARGET cddgmp cddlib)
set(BARVINOK_HAVE_CDDLIB OFF)
if(CDDLIB_FOUND)
	cmake_push_check_state(RESET)
	set(CMAKE_REQUIRED_INCLUDES ${CDDLIB_INCLUDE_DIRS})
	set(CMAKE_REQUIRED_LIBRARIES PkgConfig::CDDLIB PkgConfig::GMP)
	check_cxx_source_compiles(
		"#define GMPRATIONAL
		 #include <cddlib/setoper.h>
		 #include <cddlib/cdd.h>
		 int main() { mytype a; dd_init(a); dd_SetMatrixObjective(nullptr, dd_LPmax); return 0; }"
		PESTO_BARVINOK_HAVE_CDDLIB
	)
	cmake_pop_check_state()
	set(BARVINOK_HAVE_CDDLIB ${PESTO_BARVINOK_HAVE_CDDLIB})
endif()
# The installed package looks for cddlib again when barvinok uses it.
set_property(GLOBAL PROPERTY PESTO_BARVINOK_HAVE_CDDLIB ${BARVINOK_HAVE_CDDLIB})
message(STATUS "barvinok: cddlib support ${BARVINOK_HAVE_CDDLIB}")

# barvinok/set.h and barvinok/NTL.h: "broken" variants for C++ libraries whose <set> declares a
# negate() function (configure's compile-only check).
cmake_push_check_state(RESET)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
check_cxx_source_compiles(
	"#include <set>
	 void negate();
	 void f() { negate(); }" PESTO_BARVINOK_SET_H_NORMAL
)
cmake_pop_check_state()
if(PESTO_BARVINOK_SET_H_NORMAL)
	set(suffix normal)
else()
	set(suffix broken)
endif()

# Public headers, copied so that consumers do not see barvinok's private ones.
# cmake-format: off
set(public_headers
	NTL_QQ.h isl.h barvinok.h util.h evalue.h genfun.h options.h polylib.h sample.h
	basis_reduction.h
)
# cmake-format: on
foreach(header IN LISTS public_headers)
	configure_file(${src}/barvinok/${header} ${bin}/include/barvinok/${header} COPYONLY)
endforeach()
configure_file(${src}/barvinok/set.h.${suffix} ${bin}/include/barvinok/set.h COPYONLY)
configure_file(${src}/barvinok/NTL.h.${suffix} ${bin}/include/barvinok/NTL.h COPYONLY)

set(BARVINOK_VERSION 0.41.8)
if(BARVINOK_HAVE_CDDLIB)
	set(HAVE_LIBCDDGMP 1)
endif()
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/config.h.in ${bin}/config.h)
file(CONFIGURE OUTPUT ${bin}/version.h CONTENT
	 "#define GIT_HEAD_ID \"${PESTO_DEP_barvinok_TAG}\"\n"
)

# zsolve (4ti2), built with NDEBUG as upstream.
# cmake-format: off
pesto_dep_sources(zsolve_sources ${src}/zsolve
	cputime.c defs.c indexarray.c lattice.c libzsolve.c linearsystem.c matrix.c valuetrees.c
	varproperties.c vector.c vectorarray.c
)
# cmake-format: on
pesto_dep_library(barvinok_zsolve ${zsolve_sources})
target_compile_options(pesto_barvinok_zsolve PRIVATE -DNDEBUG)

# cmake-format: off
pesto_dep_sources(sources ${src}
	NTL_QQ.cc barvinok.cc barvinok_e.cc basis_reduction.c bernoulli.c bfcounter.cc binomial.c
	conversion.cc counter.cc decomposer.cc dpoly.cc euler.cc evalue.c evalue_isl.c genfun.cc
	genfun_constructor.cc hilbert.c hull.c ilp.c isl_aff_polylib.c isl_map_polylib.c
	isl_param_util.c lattice_point.cc lattice_width.c laurent.cc laurent_old.cc mat_util.cc
	matrix_read.cc normalization.c options.c param_polynomial.cc param_util.c polysign.c
	polysign_isl.c polysign_polylib.c reduce_domain.c reducer.cc remove_equalities.c sample.c
	scale.c scarf.cc series.cc summate.c util.c version.c vertex_cone.cc volume.c
)
# cmake-format: on
if(BARVINOK_HAVE_CDDLIB)
	pesto_dep_sources(
		cdd_sources ${src} basis_reduction_cdd.cc initcdd.cc polysign_cdd.cc polysign_cddf.cc
	)
	list(APPEND sources ${cdd_sources})
endif()
pesto_dep_library(barvinok ${sources})
# the name trahrhe's own CMake project links to
add_library(barvinok::barvinok ALIAS pesto_barvinok)
pesto_dep_public_headers(barvinok ${bin}/include)
target_include_directories(pesto_barvinok PRIVATE ${bin} ${src})
target_link_libraries(
	pesto_barvinok
	PUBLIC pesto::isl pesto::polylib NTL::NTL PkgConfig::GMP
	PRIVATE pesto::barvinok_zsolve
)
if(BARVINOK_HAVE_CDDLIB)
	target_link_libraries(pesto_barvinok PUBLIC PkgConfig::CDDLIB)
endif()

# iscc (target pesto::iscc), used by utilities/gen_maxcut.py and the TPZ benchmark regressions.
if(NOT PESTO_BUILD_ISCC)
	return()
endif()
pesto_dep_sources(iscc_sources ${src} iscc.c isl_obj_list.c isl_obj_str.c)
add_executable(pesto_iscc ${iscc_sources})
add_executable(pesto::iscc ALIAS pesto_iscc)
pesto_dep_settings(pesto_iscc)
target_include_directories(pesto_iscc PRIVATE ${bin} ${src})
target_link_libraries(pesto_iscc PRIVATE pesto::barvinok)
set_target_properties(
	pesto_iscc
	PROPERTIES OUTPUT_NAME iscc
			   EXPORT_NAME iscc
			   LINKER_LANGUAGE CXX
			   RUNTIME_OUTPUT_DIRECTORY ${PESTO_ISCC_OUTPUT_DIRECTORY}
)
set_property(GLOBAL APPEND PROPERTY PESTO_POLYHEDRAL_TARGETS pesto_iscc)
