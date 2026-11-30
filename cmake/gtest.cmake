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
if(CMAKE_VERSION VERSION_LESS "3.28")
    fetchcontent_getproperties(googletest)
    if(NOT googletest_POPULATED)
        fetchcontent_populate(googletest)
        add_subdirectory(${googletest_SOURCE_DIR} ${googletest_BINARY_DIR} EXCLUDE_FROM_ALL)
    endif()
else()
    fetchcontent_makeavailable(googletest)
endif()
