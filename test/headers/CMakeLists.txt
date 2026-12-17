#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#

# Every installed header compiles on its own (doc/conventions.md): one translation unit per header,
# which includes it twice to check its include guard. The C headers of pesto/support/ are compiled
# as C too, since C code may call them. Part of the default build: a header that needs an include it
# does not have breaks the build.

file(
	GLOB_RECURSE pesto_public_headers
	RELATIVE ${PESTO_SOURCE_HEADER_DIR}
	CONFIGURE_DEPENDS ${PESTO_SOURCE_HEADER_DIR}/pesto/*.hpp ${PESTO_SOURCE_HEADER_DIR}/pesto/*.h
)
list(APPEND pesto_public_headers pesto/version.hpp)
list(SORT pesto_public_headers)

set(pesto_header_sources)
foreach(header IN LISTS pesto_public_headers)
	string(MAKE_C_IDENTIFIER ${header} name)
	set(content "#include <${header}>\n#include <${header}>\n")
	set(languages cpp)
	if(header MATCHES "\\.h$")
		list(APPEND languages c)
	endif()
	foreach(language IN LISTS languages)
		set(source ${CMAKE_CURRENT_BINARY_DIR}/${name}.${language})
		file(CONFIGURE OUTPUT ${source} CONTENT "${content}")
		list(APPEND pesto_header_sources ${source})
	endforeach()
endforeach()

add_library(pesto_header_check OBJECT ${pesto_header_sources})
target_link_libraries(pesto_header_check PRIVATE pesto::pesto)
