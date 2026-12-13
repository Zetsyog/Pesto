#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#

include(FetchContent)

pesto_dep_source_args(spdlog _spdlog_src)
FetchContent_Declare(spdlog ${_spdlog_src})

FetchContent_MakeAvailable(spdlog)
