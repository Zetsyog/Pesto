#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# ChLORe, the CHunky Loop Optimization Recoverer: the library, without its command line (chlore.cc).
# Its API (<chlore/chlore.h>) is C++.

set(src ${PESTO_DEP_SOURCE_DIR})

pesto_dep_sources(sources ${src} beta.cc beta_uncover.cc whiteboxing.cc)
pesto_dep_library(chlore ${sources})
pesto_dep_public_headers(chlore ${src}/include)
target_include_directories(pesto_chlore PRIVATE ${src})
target_link_libraries(pesto_chlore PUBLIC pesto::osl pesto::clay pesto::cloog)
