#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# PipLib, double precision (long long) variant only: candl includes piplib/piplib64.h.

set(src ${PESTO_DEP_SOURCE_DIR})

pesto_dep_sources(
	sources
	${src}/source
	integrer.c
	piplib.c
	sol.c
	tab.c
	traiter.c
)
pesto_dep_library(piplib ${sources})
target_compile_definitions(pesto_piplib PRIVATE PIPLIB_INT_DP)
pesto_dep_public_headers(piplib ${src}/include)
target_include_directories(pesto_piplib PRIVATE ${src}/source)
