#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# OpenScop Library (osl), with GMP support (multiple precision) unless PESTO_WITH_GMP=OFF.

set(src ${PESTO_DEP_SOURCE_DIR})
set(bin ${CMAKE_CURRENT_BINARY_DIR})

set(PACKAGE_VERSION 0.9.8)
configure_file(${src}/include/osl/scop.h.in ${bin}/include/osl/scop.h @ONLY)

# cmake-format: off
pesto_dep_sources(sources ${src}/source
	body.c generic.c int.c interface.c names.c relation.c relation_list.c scop.c statement.c
	strings.c util.c vector.c
	extensions/annotation.c extensions/arrays.c extensions/clay.c extensions/comment.c
	extensions/coordinates.c extensions/dependence.c extensions/extbody.c extensions/irregular.c
	extensions/loop.c extensions/null.c extensions/pluto_unroll.c extensions/private.c
	extensions/region.c extensions/scatinfos.c extensions/scatnames.c extensions/symbols.c
	extensions/textual.c
)
# cmake-format: on
pesto_dep_library(osl ${sources})
pesto_dep_public_headers(osl ${bin}/include ${src}/include)
# Only osl's own sources see the GMP member of osl_int_t (it is a pointer either way), as in the
# upstream build. Without it, osl's default precision is 64 bits.
if(PESTO_WITH_GMP)
	target_compile_definitions(pesto_osl PRIVATE OSL_GMP_IS_HERE)
	target_link_libraries(pesto_osl PUBLIC PkgConfig::GMP)
endif()
