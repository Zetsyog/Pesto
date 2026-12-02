#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#


# Google Test
pesto_dep_source_args(googletest _googletest_src)
fetchcontent_declare(
    googletest
    ${_googletest_src}
    EXCLUDE_FROM_ALL
)
fetchcontent_makeavailable(googletest)
