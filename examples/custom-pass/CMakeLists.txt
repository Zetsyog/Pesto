# Example: a new pesto pass, written outside the pesto tree, in a shared library.
#
# libloopstats.so holds LoopStatsPass and runs it after Pluto. libpesto and the polyhedral libraries
# are static and position independent: they are linked into the shared library, privately, so that
# its users (here run_stats, a C program) see only its C interface. See doc/library.md.

cmake_minimum_required(VERSION 3.28)
project(pesto_example_custom_pass LANGUAGES C CXX)

include(FetchContent)
FetchContent_Declare(
	pesto
	GIT_REPOSITORY https://gitlab.inria.fr/crossett/pesto.git
	GIT_TAG main # pin a release tag or a commit in a real project
)
set(PESTO_POLYHEDRAL_LIBS clan)
FetchContent_MakeAvailable(pesto)

add_library(loopstats SHARED LoopStatsPass.cpp loopstats.cpp)
target_compile_features(loopstats PRIVATE cxx_std_23)
target_include_directories(loopstats PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(loopstats PRIVATE pesto::pesto pesto::clan)
# Export loopstats_run only: hide the example's own C++ symbols and those of the static libraries
# (libpesto, the polyhedral libraries, spdlog, muparser). GNU ld / lld.
set_target_properties(loopstats PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_link_options(loopstats PRIVATE -Wl,--exclude-libs,ALL)

add_executable(run_stats main.c)
target_link_libraries(run_stats PRIVATE loopstats)
