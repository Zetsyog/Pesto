#
# Pesto - A polyhedral loop nest optimizer
#
# SPDX-License-Identifier: MIT
#
# Copyright (c) 2024 Clément Rossetti
#
# Pinned sources of every third-party dependency fetched at configure time.
#
# The sources are downloaded unchanged with FetchContent. The C++ libraries (json, muparser,
# spdlog, googletest) are built by their own CMake projects (cmake/<dep>.cmake). The polyhedral
# libraries are built by pesto's own CMake definitions in cmake/deps/<name>/, added by
# pesto_add_dep(), except trahrhe, a CMake project added as a subproject by
# pesto_add_cmake_dep(). When a vendored archive ${PESTO_VENDOR_DIR}/<name>.tar.gz exists (release
# source tarballs ship them, see utilities/release/vendor_deps.sh) it is used instead of the
# network. Git submodules of the dependencies are never fetched.
#
# Script mode, used by the release scripts, prints one "name|url|rev" line per dep (rev is empty
# for archive downloads):
#   cmake -DPESTO_DEPS_LIST=ON -P cmake/deps.cmake
#
# Test-only benchmark sources (test/regression/benchmarks.cmake) are not listed here: they are
# not needed to build pesto.

set(PESTO_DEPS "")

# pesto_dep(<name> GIT <url> TAG <rev>) or pesto_dep(<name> URL <url>)
function(pesto_dep name)
    cmake_parse_arguments(D "" "GIT;TAG;URL" "" ${ARGN})
    set(PESTO_DEPS ${PESTO_DEPS} ${name} PARENT_SCOPE)
    set(PESTO_DEP_${name}_GIT "${D_GIT}" PARENT_SCOPE)
    set(PESTO_DEP_${name}_TAG "${D_TAG}" PARENT_SCOPE)
    set(PESTO_DEP_${name}_URL "${D_URL}" PARENT_SCOPE)
endfunction()

# cmake-format: off
pesto_dep(spdlog     GIT https://github.com/gabime/spdlog.git                    TAG v1.17.0)
pesto_dep(googletest GIT https://github.com/google/googletest.git                TAG b514bdc898e2951020cbdca1304b75f5950d1f59) # v1.15.2
pesto_dep(json       URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz)
pesto_dep(muparser   URL https://github.com/beltoforion/muparser/archive/refs/tags/v2.3.5.zip)
pesto_dep(piplib     GIT https://github.com/periscop/piplib.git                  TAG 89090bfd8497c5a196ec1b1e3f314d9f8e20dacb)
pesto_dep(osl        GIT https://github.com/periscop/openscop.git                TAG 2f8617355f095c05ef78cd3762c2fd1cdb9a629f) # 0.9.8
pesto_dep(candl      GIT https://github.com/periscop/candl.git                   TAG 6820f76b7b6b29222ba9cd1e6c0cc4e08b561dc8)
pesto_dep(polylib    GIT https://github.com/vincentloechner/polylib.git          TAG 9822337ad3f75477a4c8d860e361d92e47bffe0c)
pesto_dep(isl        GIT https://github.com/bondhugula/isl-for-pluto.git         TAG 0114734350a32cbc6811cfc12693f3f40d14621b)
pesto_dep(pluto      GIT https://gitlab.inria.fr/crossett/pluto-openscop.git     TAG dacbfd98ee9b71de6c7ed52c1c68495a972937b4)
pesto_dep(cloog      GIT https://github.com/periscop/cloog.git                   TAG 059654afb0a7b2716073167423afd06002886cad)
pesto_dep(clan       GIT https://github.com/Fley14/clan.git                      TAG cc911383c37624af7cf874d36b99ad3c092daafc)
pesto_dep(barvinok   GIT https://repo.or.cz/barvinok.git                         TAG barvinok-0.41.8)
pesto_dep(trahrhe    GIT https://github.com/Zetsyog/trahrhe-blitzcrank.git       TAG 211e0737151ae6c7afa33f4d5ce333ff17426ec3)
# cmake-format: on

if(CMAKE_SCRIPT_MODE_FILE)
    if(PESTO_DEPS_LIST)
        foreach(dep IN LISTS PESTO_DEPS)
            if(PESTO_DEP_${dep}_GIT)
                set(_line "${dep}|${PESTO_DEP_${dep}_GIT}|${PESTO_DEP_${dep}_TAG}")
            else()
                set(_line "${dep}|${PESTO_DEP_${dep}_URL}|")
            endif()
            execute_process(COMMAND ${CMAKE_COMMAND} -E echo "${_line}")
        endforeach()
    endif()
    return()
endif()

include(FetchContent)

set(PESTO_VENDOR_DIR
    "${CMAKE_SOURCE_DIR}/vendor"
    CACHE PATH "Directory holding vendored dependency archives (<name>.tar.gz)"
)

# Sets <outvar> to the FetchContent_Declare download arguments of <name>.
function(pesto_dep_source_args name outvar)
    if(NOT DEFINED PESTO_DEP_${name}_GIT)
        message(FATAL_ERROR "pesto_dep_source_args: unknown dependency '${name}'")
    endif()
    set(_vendored "${PESTO_VENDOR_DIR}/${name}.tar.gz")
    if(EXISTS "${_vendored}")
        message(STATUS "${name}: using vendored ${_vendored}")
        set(_args URL "${_vendored}" DOWNLOAD_EXTRACT_TIMESTAMP true)
    elseif(PESTO_DEP_${name}_GIT)
        set(_args GIT_REPOSITORY "${PESTO_DEP_${name}_GIT}" GIT_TAG "${PESTO_DEP_${name}_TAG}")
    else()
        set(_args URL "${PESTO_DEP_${name}_URL}" DOWNLOAD_EXTRACT_TIMESTAMP true)
    endif()
    set(${outvar} "${_args}" PARENT_SCOPE)
endfunction()

# pesto_add_dep(<name>): downloads the pinned sources of <name> and builds them with
# cmake/deps/<name>/CMakeLists.txt, which finds them in PESTO_DEP_SOURCE_DIR.
function(pesto_add_dep name)
    message(STATUS "Fetching ${name}")
    pesto_dep_source_args(${name} _src)
    # SOURCE_SUBDIR points nowhere: the upstream build files are never used. GIT_SUBMODULES ""
    # (inline: an empty element would not survive a list variable) skips the submodules, which
    # only bundle other dependencies pesto builds itself. CMake < 3.30 drops that empty argument in
    # its ExternalProject sub-build (no CMP0168), so the submodules are cloned anyway, but not used.
    fetchcontent_declare(${name} ${_src} GIT_SUBMODULES "" SOURCE_SUBDIR pesto-do-not-build)
    fetchcontent_makeavailable(${name})
    fetchcontent_getproperties(${name} SOURCE_DIR PESTO_DEP_SOURCE_DIR)
    add_subdirectory(
        ${PROJECT_SOURCE_DIR}/cmake/deps/${name} ${CMAKE_BINARY_DIR}/_deps/${name}-pesto
        EXCLUDE_FROM_ALL
    )
endfunction()

# pesto_add_cmake_dep(<name>): downloads the pinned sources of <name> and builds them with their
# own CMake project, as a subproject excluded from the default target. Set the project's options
# as normal variables before calling it.
function(pesto_add_cmake_dep name)
    message(STATUS "Fetching ${name}")
    pesto_dep_source_args(${name} _src)
    fetchcontent_declare(${name} ${_src} GIT_SUBMODULES "" EXCLUDE_FROM_ALL)
    fetchcontent_makeavailable(${name})
endfunction()

include(${CMAKE_CURRENT_LIST_DIR}/deps/common.cmake)
