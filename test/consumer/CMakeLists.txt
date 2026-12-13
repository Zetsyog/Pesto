# Consumer tests (label "consumer"): the projects of examples/ are configured, built and run in
# scratch directories against this source tree, as another project would use pesto (doc/cmake.md,
# doc/polyhedral.md):
#
# * consumer-fetchcontent: FetchContent, pesto::pesto; the parent's cache is left alone
# * consumer-polyhedral-only: FetchContent(SOURCE_SUBDIR polyhedral), isl, osl and polylib only
# * consumer-custom-pass: a pass in a shared library (position independent static libraries)
# * consumer-find_package: find_package(pesto) on `cmake --install` of this build
#
# They reuse the sources this build fetched (FETCHCONTENT_SOURCE_DIR_<NAME>): no network. Each
# FetchContent case builds pesto again, so they take minutes: run them with ctest -L consumer.

set(_examples_dir ${PROJECT_SOURCE_DIR}/examples)
set(_work_dir ${CMAKE_CURRENT_BINARY_DIR})

# The sources of every fetched dependency, for the examples' FetchContent.
set(_fetch_args -DFETCHCONTENT_SOURCE_DIR_PESTO=${PROJECT_SOURCE_DIR})
foreach(dep IN LISTS PESTO_DEPS)
	FetchContent_GetProperties(${dep} SOURCE_DIR _dep_source_dir)
	if(_dep_source_dir)
		string(TOUPPER ${dep} _upper)
		list(APPEND _fetch_args -DFETCHCONTENT_SOURCE_DIR_${_upper}=${_dep_source_dir})
	endif()
endforeach()

set(_common_args -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER} -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
				 -DCMAKE_BUILD_TYPE=Release
)
# A sanitized libpesto (PESTO_ENABLE_SANITIZERS) needs the sanitizer runtimes in the programs that
# link the installed package. They are static, as in cmake/compiler_checks.cmake: a dynamic libasan
# must be the first library loaded, which an LD_PRELOAD in the environment breaks.
set(_installed_args "")
if(PESTO_ENABLE_SANITIZERS)
	if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
		set(_static_runtimes "-static-libsan")
	else()
		set(_static_runtimes "-static-libasan -static-libubsan")
	endif()
	set(_installed_args "-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined ${_static_runtimes}")
endif()

# consumer_test(<name> <example> RUN <program> [ARGS <configure args>...] [CHECK <code>]): <code> is
# CMake code run after the build, with BINARY_DIR the example's build directory.
function(consumer_test name example)
	cmake_parse_arguments(T "" "RUN;CHECK" "ARGS" ${ARGN})
	add_test(
		NAME consumer-${name}
		COMMAND
			${CMAKE_COMMAND} -DSOURCE_DIR=${_examples_dir}/${example}
			-DBINARY_DIR=${_work_dir}/${name} -DRUN=${T_RUN} "-DCHECK=${T_CHECK}"
			"-DCONFIGURE_ARGS=${_common_args};${T_ARGS}" -P
			${CMAKE_CURRENT_SOURCE_DIR}/run_example.cmake
	)
	set_tests_properties(consumer-${name} PROPERTIES LABELS consumer TIMEOUT 1800)
endfunction()

consumer_test(
	fetchcontent
	fetchcontent
	RUN
	optimize
	ARGS
	${_fetch_args}
	-DBUILD_SHARED_LIBS=ON
	# As a subproject: no command line, and the parent's BUILD_SHARED_LIBS is untouched.
	CHECK
	[[
		if(EXISTS ${BINARY_DIR}/_deps/pesto-build/cli)
			message(FATAL_ERROR "pesto built its command line as a subproject")
		endif()
		file(STRINGS ${BINARY_DIR}/CMakeCache.txt shared REGEX "^BUILD_SHARED_LIBS:")
		if(NOT shared MATCHES "=ON$")
			message(FATAL_ERROR "pesto changed the parent's BUILD_SHARED_LIBS: ${shared}")
		endif()
	]]
)
consumer_test(
	polyhedral-only
	polyhedral-only
	RUN
	polyhedra
	ARGS
	${_fetch_args}
	# Only the requested libraries are built.
	CHECK
	[[
		if(EXISTS ${BINARY_DIR}/_deps/pesto-build/barvinok OR EXISTS ${BINARY_DIR}/_deps/pesto-build/lib)
			message(FATAL_ERROR "the polyhedral-only build built more than isl, osl and polylib")
		endif()
	]]
)
consumer_test(custom-pass custom-pass RUN run_stats ARGS ${_fetch_args})

# find_package: install this build, then use the package.
add_test(NAME consumer-install COMMAND ${CMAKE_COMMAND} --install ${PROJECT_BINARY_DIR} --prefix
									   ${_work_dir}/prefix
)
set_tests_properties(
	consumer-install PROPERTIES LABELS consumer FIXTURES_SETUP consumer-prefix TIMEOUT 300
)
consumer_test(
	find_package
	find_package
	RUN
	optimize
	ARGS
	-DCMAKE_PREFIX_PATH=${_work_dir}/prefix
	${_installed_args}
)
set_tests_properties(consumer-find_package PROPERTIES FIXTURES_REQUIRED consumer-prefix)
