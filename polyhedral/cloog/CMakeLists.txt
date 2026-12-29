#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# CLooG, isl backend, with OpenScop support (target: cloog, libcloog-isl). Its integers are GMP's,
# or long long with PESTO_WITH_GMP=OFF (configure --with-bits=64).

set(src ${PESTO_DEP_SOURCE_DIR})
set(bin ${CMAKE_CURRENT_BINARY_DIR})

set(VERSION_MAJOR 0)
set(VERSION_MINOR 21)
set(VERSION_REVISION 1)
if(PESTO_WITH_GMP)
	set(BITS gmp)
	set(CLOOG_INT_CONFIGURE CLOOG_INT_GMP)
else()
	set(BITS 64)
	set(CLOOG_INT_CONFIGURE CLOOG_INT_LONG_LONG)
endif()
configure_file(${src}/include/cloog/version.h.in ${bin}/include/cloog/version.h @ONLY)
configure_file(${src}/include/cloog/int.h.in ${bin}/include/cloog/int.h @ONLY)
configure_file(${src}/source/version.c.in ${bin}/source/version.c @ONLY)
string(SUBSTRING "${PESTO_DEP_cloog_TAG}" 0 7 CLOOG_GIT_HEAD)
file(
	CONFIGURE
	OUTPUT
	${bin}/version.h
	CONTENT
	"#define CLOOG_HEAD \"${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_REVISION}-${CLOOG_GIT_HEAD}\"\n"
)

# cmake-format: off
pesto_dep_sources(sources ${src}/source
	block.c clast.c matrix.c state.c input.c int.c loop.c names.c options.c pprint.c program.c
	statement.c stride.c union_domain.c util.c
	isl/domain.c isl/constraints.c isl/backend.c
)
# cmake-format: on
pesto_dep_library(cloog ${sources} ${bin}/source/version.c)
target_compile_definitions(pesto_cloog PRIVATE OSL_SUPPORT)
if(PESTO_WITH_GMP)
	target_compile_definitions(pesto_cloog PRIVATE ISL_USING_GMP_VAL=1)
else()
	# cloog/int.h includes <string.h> for GMP integers only, and union_domain.c calls strdup().
	target_compile_options(pesto_cloog PRIVATE -include string.h)
endif()
pesto_dep_public_headers(cloog ${bin}/include ${src}/include)
target_include_directories(pesto_cloog PRIVATE ${bin})
target_link_libraries(pesto_cloog PUBLIC pesto::isl pesto::osl)
if(PESTO_WITH_GMP)
	target_link_libraries(pesto_cloog PUBLIC PkgConfig::GMP)
endif()
