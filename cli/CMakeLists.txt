#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#

# ##################################################################################################
# Pesto CLI
# ##################################################################################################

# Sources files
set(PESTOBIN_SOURCES src/main.cpp src/CLI.cpp src/Options.cpp)

# Add executable
add_executable(pesto-cli ${PESTOBIN_SOURCES})
# iscc (build/bin/iscc) is not linked in, but the TPZ tooling and tests use it.
if(TARGET pesto::iscc)
	add_dependencies(pesto-cli pesto_iscc)
endif()

# Add include directories
target_include_directories(pesto-cli PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# libpesto dependency
target_link_libraries(pesto-cli pesto::pesto)

set_target_properties(pesto-cli PROPERTIES OUTPUT_NAME "pesto")
# The shared polyhedral libraries (PESTO_SHARED_LGPL, PESTO_POLYHEDRAL_SHARED) are installed in
# ../lib, next to bin/.
if(PESTO_SHARED_LGPL OR PESTO_POLYHEDRAL_SHARED)
	include(GNUInstallDirs)
	set_target_properties(pesto-cli PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
endif()
