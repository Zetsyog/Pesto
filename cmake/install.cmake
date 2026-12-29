#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# Install rules (PESTO_INSTALL): the pesto command, libpesto, its headers and the CMake package
# pesto, which imports pesto::pesto. The polyhedral libraries are installed by polyhedral/ as the
# package pesto-polyhedral, which the package pesto finds. See doc/cmake.md.

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

if(PESTO_BUILD_CLI)
	install(TARGETS pesto-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(NOT PESTO_BUILD_LIB)
	return()
endif()

set(PESTO_CMAKE_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/pesto)

install(
	TARGETS pesto
	EXPORT pestoTargets
	ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
# The headers of this build (PESTO_PUBLIC_HEADERS, from lib/CMakeLists.txt): not those of the parts
# left out. config.hpp and version.hpp are generated.
foreach(header IN LISTS PESTO_PUBLIC_HEADERS)
	get_filename_component(dir ${header} DIRECTORY)
	if(EXISTS ${PESTO_SOURCE_HEADER_DIR}/${header})
		install(FILES ${PESTO_SOURCE_HEADER_DIR}/${header}
				DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${dir}
		)
	else()
		install(FILES ${PESTO_BINARY_HEADER_DIR}/${header}
				DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${dir}
		)
	endif()
endforeach()
install(
	EXPORT pestoTargets
	NAMESPACE pesto::
	DESTINATION ${PESTO_CMAKE_DIR}
)

configure_package_config_file(
	${CMAKE_CURRENT_LIST_DIR}/pestoConfig.cmake.in ${PROJECT_BINARY_DIR}/pestoConfig.cmake
	INSTALL_DESTINATION ${PESTO_CMAKE_DIR}
)
write_basic_package_version_file(
	${PROJECT_BINARY_DIR}/pestoConfigVersion.cmake COMPATIBILITY SameMajorVersion
)
install(FILES ${PROJECT_BINARY_DIR}/pestoConfig.cmake ${PROJECT_BINARY_DIR}/pestoConfigVersion.cmake
		DESTINATION ${PESTO_CMAKE_DIR}
)
