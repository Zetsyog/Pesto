#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# Integer Set Library (isl), C library only (no generated C++/Python bindings). Its integers are
# GMP's, or with PESTO_WITH_GMP=OFF those of imath (bundled with isl, MIT), with the small integer
# optimization, as isl's configure --with-int=imath.

set(src ${PESTO_DEP_SOURCE_DIR})
set(bin ${CMAKE_CURRENT_BINARY_DIR})

set(imath_sources "")
if(PESTO_WITH_GMP)
	set(ISL_MP_DEFINES
		"#define HAVE_DECL_MP_GET_MEMORY_FUNCTIONS 1\n#define HAVE_LIBGMP 1\n#define USE_GMP_FOR_MP"
	)
	set(mp_sources isl_gmp.c isl_val_gmp.c)
else()
	set(ISL_MP_DEFINES "#define USE_IMATH_FOR_MP\n#define USE_SMALL_INT_OPT")
	set(mp_sources isl_imath.c isl_int_sioimath.c isl_val_sioimath.c)
	# imath is a git submodule of isl, pinned on its own (cmake/deps.json). isl's imath_wrap/ files
	# include ../imath/: both are copied side by side into the build directory, so that the sources
	# stay untouched.
	message(STATUS "Fetching imath")
	pesto_dep_source_args(imath _imath_src)
	FetchContent_Declare(imath ${_imath_src} SOURCE_SUBDIR pesto-do-not-build)
	FetchContent_MakeAvailable(imath)
	FetchContent_GetProperties(imath SOURCE_DIR imath_src)
	file(COPY ${src}/imath_wrap DESTINATION ${bin})
	file(
		COPY ${imath_src}/
		DESTINATION ${bin}/imath
		FILES_MATCHING
		PATTERN "*.[ch]"
	)
	set(imath_sources ${bin}/imath_wrap/gmp_compat.c ${bin}/imath_wrap/imath.c
					  ${bin}/imath_wrap/imrat.c
	)
endif()
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/isl_config.h.in ${bin}/isl_config.h @ONLY)
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/stdint.h ${bin}/include/isl/stdint.h COPYONLY)
string(SUBSTRING "${PESTO_DEP_isl_TAG}" 0 8 ISL_GIT_HEAD_ID)
file(CONFIGURE OUTPUT ${bin}/gitversion.h CONTENT "#define GIT_HEAD_ID \"${ISL_GIT_HEAD_ID}\"\n")

# cmake-format: off
pesto_dep_sources(sources ${src}
	${mp_sources}
	basis_reduction_tab.c isl_aff.c isl_aff_map.c isl_affine_hull.c isl_arg.c isl_ast.c
	isl_ast_build.c isl_ast_build_expr.c isl_ast_codegen.c isl_ast_graft.c isl_bernstein.c
	isl_blk.c isl_bound.c isl_box.c isl_coalesce.c isl_constraint.c isl_convex_hull.c isl_ctx.c
	isl_deprecated.c isl_dim_map.c isl_equalities.c isl_factorization.c isl_farkas.c isl_ffs.c
	isl_flow.c isl_fold.c isl_hash.c isl_id.c isl_id_set.c isl_id_to_ast_expr.c isl_id_to_id.c
	isl_id_to_pw_aff.c isl_ilp.c isl_input.c isl_local.c isl_local_space.c isl_lp.c isl_map.c
	isl_map_list.c isl_map_simplify.c isl_map_subtract.c isl_map_to_basic_set.c isl_mat.c
	isl_morph.c isl_obj.c isl_options.c isl_output.c isl_point.c isl_polynomial.c isl_printer.c
	isl_range.c isl_reordering.c isl_sample.c isl_scan.c isl_schedule.c isl_schedule_band.c
	isl_schedule_constraints.c isl_schedule_node.c isl_schedule_read.c isl_schedule_tree.c
	isl_scheduler.c isl_scheduler_clustering.c isl_scheduler_scc.c isl_seq.c isl_set_list.c
	isl_set_to_ast_graft_list.c isl_sort.c isl_space.c isl_stream.c isl_stride.c isl_tab.c
	isl_tab_pip.c isl_tarjan.c isl_transitive_closure.c isl_union_map.c isl_val.c isl_vec.c
	isl_version.c isl_vertices.c print.c
)
# cmake-format: on
pesto_dep_library(isl ${sources} ${imath_sources})
# Without GMP, isl/val_gmp.h (the GMP conversions) has no implementation: it is not installed.
set(excluded "")
if(NOT PESTO_WITH_GMP)
	set(excluded EXCLUDE val_gmp.h)
endif()
pesto_dep_public_headers(isl ${bin}/include ${src}/include ${excluded})
target_include_directories(pesto_isl PRIVATE ${bin} ${src})
if(NOT PESTO_WITH_GMP)
	# isl_imath.h includes <imath.h> and <gmp_compat.h>: the wrappers.
	target_include_directories(pesto_isl PRIVATE ${bin}/imath_wrap)
endif()
if(PESTO_WITH_GMP)
	target_link_libraries(pesto_isl PUBLIC PkgConfig::GMP)
endif()
