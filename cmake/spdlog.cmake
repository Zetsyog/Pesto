#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#

# spdlog (target spdlog::spdlog). It is installed with pesto (PESTO_INSTALL): libpesto's public
# headers include it.
pesto_dep_source_args(spdlog _spdlog_src)
FetchContent_Declare(spdlog ${_spdlog_src})
block()
set(BUILD_SHARED_LIBS OFF) # static like libpesto, whatever a parent project builds
set(SPDLOG_INSTALL ${PESTO_INSTALL})
# std::format instead of the bundled fmt: one library fewer in libpesto's interface.
set(SPDLOG_USE_STD_FORMAT ON)
FetchContent_MakeAvailable(spdlog)
endblock()
