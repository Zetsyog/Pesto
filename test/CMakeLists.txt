# Test scripts (test/harness/*.py) are plain-stdlib Python, run with -I so the environment cannot
# inject modules, and -B so they never write into the source tree.
find_package(
	Python3 3.10
	COMPONENTS Interpreter
	REQUIRED
)
set(PESTO_TEST_PYTHON "${Python3_EXECUTABLE}" -I -B)
set(PESTO_TEST_HARNESS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/harness")

# pesto_pipeline_available(<out-var> <test> [PASSES <uuid>...] [CONFIGS <file>...]): TRUE when this
# build has every pass the test runs (see doc/cmake.md): those named, and the "uuid" values of the
# pipeline configuration files. Every case run on a C file also needs clan. A <test> left out is
# counted in the summary at the end.
function(pesto_pipeline_available var test)
	cmake_parse_arguments(PARSE_ARGV 2 arg "" "" "PASSES;CONFIGS")
	set(uuids ${arg_PASSES})
	foreach(config IN LISTS arg_CONFIGS)
		file(READ ${config} content)
		string(REGEX MATCHALL "\"uuid\"[ \t\r\n]*:[ \t\r\n]*\"[^\"]+\"" found "${content}")
		list(TRANSFORM found REPLACE ".*:[ \t\r\n]*\"([^\"]+)\"" "\\1")
		list(APPEND uuids ${found})
		set_property(
			DIRECTORY
			APPEND
			PROPERTY CMAKE_CONFIGURE_DEPENDS ${config}
		)
	endforeach()
	set(available ${PESTO_WITH_CLAN})
	foreach(uuid IN LISTS uuids)
		if(NOT uuid IN_LIST PESTO_BUILT_PASSES)
			set(available FALSE)
		endif()
	endforeach()
	if(NOT available)
		set_property(GLOBAL APPEND PROPERTY PESTO_TESTS_LEFT_OUT ${test})
	endif()
	set(${var}
		${available}
		PARENT_SCOPE
	)
endfunction()

# unit tests (Google Test)
add_subdirectory(GTest)
# every installed header compiles on its own
add_subdirectory(headers)
add_subdirectory(regression)

# Fast correctness checks, independent of the external benchmark suites. The passes they run
# (test/harness/workflow.py): the default pipeline is codegen-cloog; "errors" tries every pass.
set(_workflow_passes_default codegen-cloog)
set(_workflow_configs_json ${CMAKE_CURRENT_SOURCE_DIR}/workflow/default.json)
set(_workflow_passes_skew skew codegen-cloog)
set(_workflow_passes_errors ${PESTO_BUILT_PASSES} ${PESTO_MISSING_PASSES})
list(TRANSFORM _workflow_passes_errors REPLACE "\\|.*" "")
set(_workflow_passes_concurrent codegen-cloog)
foreach(workflow_case IN ITEMS default json skew errors concurrent)
	pesto_pipeline_available(
		available workflow-${workflow_case} PASSES ${_workflow_passes_${workflow_case}} CONFIGS
		${_workflow_configs_${workflow_case}}
	)
	if(NOT available)
		continue()
	endif()
	add_test(
		NAME workflow-${workflow_case}
		COMMAND
			${PESTO_TEST_PYTHON} ${PESTO_TEST_HARNESS_DIR}/workflow.py --pesto
			$<TARGET_FILE:pesto-cli> --cc ${CMAKE_C_COMPILER} --case ${workflow_case} --source-dir
			${CMAKE_CURRENT_SOURCE_DIR}/workflow --work-dir
			${CMAKE_CURRENT_BINARY_DIR}/workflow-${workflow_case}
	)
	set_tests_properties(workflow-${workflow_case} PROPERTIES LABELS workflow TIMEOUT 120)
endforeach()

add_custom_target(
	check-workflow
	COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure -L workflow
	DEPENDS pesto-cli pesto_gtest
	WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
	COMMENT "Checking transform, compile, and result comparison workflows"
)

# The examples/ projects, built as other projects would use pesto (ctest -L consumer). They build a
# full pesto, from the dependency sources of this one: only in a build with every switch on.
if(PESTO_WITH_CLAN AND NOT PESTO_MISSING_PASSES)
	add_subdirectory(consumer)
else()
	set_property(GLOBAL APPEND PROPERTY PESTO_TESTS_LEFT_OUT consumer-*)
endif()

# What this build left out (see pesto_pipeline_available); the probe's own cases are not counted.
get_property(_pesto_left_out GLOBAL PROPERTY PESTO_TESTS_LEFT_OUT)
list(FILTER _pesto_left_out EXCLUDE REGEX "^probe-")
if(_pesto_left_out)
	list(LENGTH _pesto_left_out _pesto_left_out_count)
	if(_pesto_left_out_count GREATER 20)
		list(SUBLIST _pesto_left_out 0 20 _pesto_left_out)
		list(APPEND _pesto_left_out "...")
	endif()
	list(JOIN _pesto_left_out " " _pesto_left_out)
	message(STATUS "Tests left out, for want of their passes (${_pesto_left_out_count}): "
				   "${_pesto_left_out}"
	)
endif()

# Performance benchmark repository (pesto-bench). Correctness on PolyBench and NPDP is covered by
# test/regression/benchmarks.cmake, which fetches its own pinned sources; this checkout only serves
# the performance scripts.
option(PESTO_ENABLE_BENCHMARKS "Fetch the pesto-bench performance benchmark repository" ON)
if(NOT PESTO_ENABLE_BENCHMARKS)
	return()
endif()
