#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# Clay, the Chunky Loop Alteration wizardrY: the library, without its command line (clay.c).

set(src ${PESTO_DEP_SOURCE_DIR})
set(bin ${CMAKE_CURRENT_BINARY_DIR})

find_package(BISON REQUIRED)
find_package(FLEX REQUIRED)

set(PACKAGE_VERSION 0.0.1)
configure_file(${src}/include/clay/macros.h.in ${bin}/include/clay/macros.h @ONLY)

# The scanner includes the parser header as "parser.h". Both are prefixed clay_yy.
bison_target(clay_parser ${src}/source/parser.y ${bin}/parser.c DEFINES_FILE ${bin}/parser.h)
flex_target(clay_scanner ${src}/source/scanner.l ${bin}/scanner.c)
add_flex_bison_dependency(clay_scanner clay_parser)

# cmake-format: off
pesto_dep_sources(sources ${src}/source
	array.c beta.c betatree.c data.c errors.c functions.c ident.c list.c options.c relation.c
	stack.c transformation.c util.c
)
# cmake-format: on
pesto_dep_library(clay ${sources} ${BISON_clay_parser_OUTPUTS} ${FLEX_clay_scanner_OUTPUTS})
pesto_dep_public_headers(clay ${bin}/include ${src}/include)
target_include_directories(pesto_clay PRIVATE ${bin})
# These macros add fields to struct clay_options (<clay/options.h>), so every user must see them:
# they are those of upstream's build. The library itself only parses the options they add; candl,
# clan and CLooG are called by the command line alone, so they are not linked.
target_compile_definitions(pesto_clay PUBLIC CLAN_LINKED CANDL_LINKED CLOOG_LINKED)
target_link_libraries(pesto_clay PUBLIC pesto::osl)
