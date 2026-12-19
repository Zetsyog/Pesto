# Example: pesto as a subproject, with FetchContent.
#
# Builds `optimize`, which extracts a SCoP from C code with clan and runs Pluto on it through
# libpesto's PassManager. See doc/cmake.md.

cmake_minimum_required(VERSION 3.28)
project(pesto_example_fetchcontent LANGUAGES C CXX)

include(FetchContent)
FetchContent_Declare(
	pesto
	GIT_REPOSITORY https://gitlab.inria.fr/crossett/pesto.git
	GIT_TAG main # pin a release tag or a commit in a real project
)
# As a subproject, pesto builds libpesto and the polyhedral libraries it needs, not its command line
# or its tests. clan is not one of them: ask for it.
set(PESTO_POLYHEDRAL_LIBS clan)
FetchContent_MakeAvailable(pesto)

add_executable(optimize main.cpp)
target_compile_features(optimize PRIVATE cxx_std_23)
target_link_libraries(optimize PRIVATE pesto::pesto pesto::clan)
