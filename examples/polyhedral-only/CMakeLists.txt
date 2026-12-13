# Example: the polyhedral libraries alone, without libpesto.
#
# Only polyhedral/ (the pesto-polyhedral project) is fetched and only the libraries named in
# PESTO_POLYHEDRAL_LIBS are built, with what they need: neither NTL nor bison or flex is required
# for these three. See doc/polyhedral.md.

cmake_minimum_required(VERSION 3.28)
project(pesto_example_polyhedral_only LANGUAGES C CXX)

include(FetchContent)
FetchContent_Declare(
	pesto
	GIT_REPOSITORY https://gitlab.inria.fr/crossett/pesto.git
	GIT_TAG main # pin a release tag or a commit in a real project
	SOURCE_SUBDIR polyhedral
)
set(PESTO_POLYHEDRAL_LIBS isl osl polylib)
FetchContent_MakeAvailable(pesto)

add_executable(polyhedra main.c)
target_link_libraries(polyhedra PRIVATE pesto::isl pesto::osl pesto::polylib)
