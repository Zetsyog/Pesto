#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#

include(FetchContent)

pesto_dep_source_args(spdlog _spdlog_src)
fetchcontent_declare(
    spdlog
    ${_spdlog_src}
)

fetchcontent_makeavailable(spdlog)
