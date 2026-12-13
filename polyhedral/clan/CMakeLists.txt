#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# Clan, the Chunky Loop Analyzer.

set(src ${PESTO_DEP_SOURCE_DIR})
set(bin ${CMAKE_CURRENT_BINARY_DIR})

find_package(BISON REQUIRED)
find_package(FLEX REQUIRED)

set(PACKAGE_VERSION 0.9.0)
configure_file(${src}/include/clan/macros.h.in ${bin}/include/clan/macros.h @ONLY)

# The sources include the parser header as <source/parser.h>. -y: yacc mode, as AM_YFLAGS.
file(MAKE_DIRECTORY ${bin}/source)
bison_target(
	clan_parser ${src}/source/parser.y ${bin}/source/parser.c
	DEFINES_FILE ${bin}/source/parser.h
	COMPILE_FLAGS "-y"
)
flex_target(clan_scanner ${src}/source/scanner.l ${bin}/source/scanner.c)
add_flex_bison_dependency(clan_scanner clan_parser)

# cmake-format: off
pesto_dep_sources(sources ${src}/source
	access.c options.c relation.c relation_list.c scop.c statement.c symbol.c vector.c
)
# cmake-format: on
pesto_dep_library(clan ${sources} ${BISON_clan_parser_OUTPUTS} ${FLEX_clan_scanner_OUTPUTS})
pesto_dep_public_headers(clan ${bin}/include ${src}/include)
target_include_directories(pesto_clan PRIVATE ${bin} ${src} ${src}/source)
target_link_libraries(pesto_clan PUBLIC pesto::osl)
