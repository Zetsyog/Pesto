#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# Build settings shared by the third-party libraries of cmake/deps/<name>/.

include_guard(GLOBAL)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GMP REQUIRED IMPORTED_TARGET GLOBAL gmp)

# pesto_dep_settings(<target>): build settings of a target built from third-party sources.
#
# The sources are old C (and C++) code: they get gnu17 instead of pesto's C23, no warnings, and
# the same optimisation in every build type. Their assertions stay on, as in their own builds.
# pesto's sanitizer flags are per-target (cmake/compiler_checks.cmake) and do not apply here.
function(pesto_dep_settings target)
    set_target_properties(
        ${target}
        PROPERTIES C_STANDARD 17
                   C_EXTENSIONS ON
                   CXX_STANDARD 17
                   CXX_EXTENSIONS ON
    )
    target_compile_options(${target} PRIVATE -w -O2 -fno-strict-aliasing -UNDEBUG)
endfunction()

# pesto_dep_library(<target> <sources>...): a static library built from third-party sources.
function(pesto_dep_library target)
    add_library(${target} STATIC ${ARGN})
    pesto_dep_settings(${target})
endfunction()

# pesto_dep_sources(<outvar> <dir> <files>...): prefixes each file with <dir>/.
function(pesto_dep_sources outvar dir)
    list(TRANSFORM ARGN PREPEND "${dir}/")
    set(${outvar} ${ARGN} PARENT_SCOPE)
endfunction()
