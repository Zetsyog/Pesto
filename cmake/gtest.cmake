#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#

# Google Test
pesto_dep_source_args(googletest _googletest_src)
FetchContent_Declare(googletest ${_googletest_src} EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(googletest)
