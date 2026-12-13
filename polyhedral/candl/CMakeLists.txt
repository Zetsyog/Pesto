#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# Candl, long long version (--enable-llint-version) on the 64-bit PipLib, without isl.

set(src ${PESTO_DEP_SOURCE_DIR})
set(bin ${CMAKE_CURRENT_BINARY_DIR})

set(PACKAGE_VERSION 0.6.3)
set(BITS 64)
set(DEFINE_HAS_ISL_LIB "")
configure_file(${src}/include/candl/macros.h.in ${bin}/include/candl/macros.h @ONLY)
configure_file(${src}/include/candl/piplib.h.in ${bin}/include/candl/piplib.h @ONLY)

# cmake-format: off
pesto_dep_sources(sources ${src}/source
	ddv.c dependence.c isl-wrapper.c label_mapping.c matrix.c options.c piplib-wrapper.c
	pruning.c scop.c statement.c util.c violation.c
)
# cmake-format: on
pesto_dep_library(candl ${sources})
target_compile_definitions(pesto_candl PRIVATE CANDL_LINEAR_VALUE_IS_LONGLONG)
pesto_dep_public_headers(candl ${bin}/include ${src}/include)
target_link_libraries(pesto_candl PUBLIC pesto::osl pesto::piplib)
