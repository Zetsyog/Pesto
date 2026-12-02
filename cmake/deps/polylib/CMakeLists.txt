#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# PolyLib, GMP variant only (the one barvinok uses), thread-safe as in its default build.

set(src ${PESTO_DEP_SOURCE_DIR})
set(bin ${CMAKE_CURRENT_BINARY_DIR})

find_package(Threads REQUIRED)

# What polylib's configure substitutes on LP64 Linux.
set(polylib32_defs "#define LINEAR_VALUE_IS_INT")
set(polylib64_defs "#define LINEAR_VALUE_IS_LONG\n#define LINEAR_VALUE_PROTECT_MULTIPLY")
configure_file(${src}/include/polylib/polylib.h.in ${bin}/include/polylib/polylib.h @ONLY)

# cmake-format: off
pesto_dep_sources(sources ${src}/source
    arith/errors.c
    kernel/errormsg.c kernel/vector.c kernel/matrix.c kernel/polyhedron.c kernel/polyparam.c
    kernel/param.c kernel/alpha.c
    ehrhart/ehrhart.c ehrhart/ext_ehrhart.c ehrhart/eval_ehrhart.c ehrhart/homogenization.c
    ehrhart/ranking.c
    kernel/matrix_addon.c kernel/matrix_permutations.c kernel/compress_parms.c kernel/SolveDio.c
    kernel/Lattice.c kernel/Matop.c kernel/NormalForms.c kernel/Zpolyhedron.c
)
# cmake-format: on
pesto_dep_library(polylib-gmp ${sources})
target_compile_definitions(polylib-gmp PRIVATE GNUMP THREAD_SAFE_POLYLIB)
target_include_directories(polylib-gmp PUBLIC ${bin}/include ${src}/include)
target_link_libraries(polylib-gmp PUBLIC PkgConfig::GMP Threads::Threads)
