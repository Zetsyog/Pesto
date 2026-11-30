#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# trahrhe library (no CLI). It runs maxima when generating code.

set(src ${PESTO_DEP_SOURCE_DIR})
set(bin ${CMAKE_CURRENT_BINARY_DIR})

find_program(MAXIMA maxima REQUIRED)
find_package(BISON REQUIRED)
find_package(FLEX REQUIRED)

# The sources include them as <trahrhe/legacy/maxima2cfloat/{parser,lexer}.h>.
set(parser_dir ${bin}/trahrhe/legacy/maxima2cfloat)
file(MAKE_DIRECTORY ${parser_dir})
bison_target(
    Maxima2CfloatParser ${src}/lib/trahrhe/legacy/Maxima2Cfloat/expression.y
    ${parser_dir}/parser.c
    DEFINES_FILE ${parser_dir}/parser.h
    COMPILE_FLAGS "--name-prefix=maxima2cfloat_"
)
flex_target(
    Maxima2CfloatLexer ${src}/lib/trahrhe/legacy/Maxima2Cfloat/expression.l
    ${parser_dir}/lexer.c
    DEFINES_FILE ${parser_dir}/lexer.h
    COMPILE_FLAGS "--prefix=maxima2cfloat_"
)
add_flex_bison_dependency(Maxima2CfloatLexer Maxima2CfloatParser)

# cmake-format: off
pesto_dep_sources(sources ${src}/lib
    trahrhe.c trahrhe/internal.c trahrhe/util.c trahrhe/legacy/codegen.c trahrhe/legacy/math.c
)
# cmake-format: on
pesto_dep_library(
    trahrhe ${sources} ${BISON_Maxima2CfloatParser_OUTPUTS} ${FLEX_Maxima2CfloatLexer_OUTPUTS}
)
# trahrhe is written in C23, like its own build.
set_target_properties(trahrhe PROPERTIES C_STANDARD 23)
target_include_directories(trahrhe PUBLIC ${src}/include PRIVATE ${bin} ${src}/lib)
target_link_libraries(trahrhe PUBLIC barvinok polylib-gmp m)
