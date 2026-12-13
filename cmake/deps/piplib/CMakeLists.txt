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
pesto_dep_library(piplib_dp ${sources})
target_compile_definitions(piplib_dp PRIVATE PIPLIB_INT_DP)
target_include_directories(
	piplib_dp
	PUBLIC ${src}/include
	PRIVATE ${src}/source
)
