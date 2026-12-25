option(PESTO_REGRESSION_SANITIZERS "Check baseline and generated C with ASan and UBSan" ON)
set(PESTO_REGRESSION_ARTIFACT_DIR
	"${CMAKE_CURRENT_BINARY_DIR}/cases"
	CACHE PATH "Directory for compiler regression sources, commands, diagnostics, and dumps"
)

if(PESTO_REGRESSION_SANITIZERS)
	include(CheckCCompilerFlag)
	include(CMakePushCheckState)
	cmake_push_check_state(RESET)
	set(CMAKE_REQUIRED_LINK_OPTIONS -fsanitize=address,undefined)
	check_c_compiler_flag("-fsanitize=address,undefined" PESTO_C_HAS_SANITIZERS)
	cmake_pop_check_state()
	if(NOT PESTO_C_HAS_SANITIZERS)
		message(
			FATAL_ERROR
				"Regression sanitizers require ASan/UBSan support; disable with -DPESTO_REGRESSION_SANITIZERS=OFF"
		)
	endif()
endif()

# pesto_regression_available(<out-var> <test> <pipeline>): whether this build has the passes of
# <pipeline>, a pipelines/*.json.in name or "default" (see pesto_pipeline_available).
function(pesto_regression_available var test pipeline)
	if(pipeline STREQUAL "default")
		pesto_pipeline_available(available ${test} PASSES codegen-cloog)
	else()
		pesto_pipeline_available(
			available ${test} CONFIGS ${CMAKE_CURRENT_SOURCE_DIR}/pipelines/${pipeline}.json.in
		)
	endif()
	set(${var}
		${available}
		PARENT_SCOPE
	)
endfunction()

# pesto_regression(<fixture> <pipeline> [TILE <size>]): TILE fills @TILE@ in pipelines with fixed
# Pluto tile sizes. Parameter-tiling pipelines (algebraic, hybrid) take none: their tile sizes are
# the DIVn macros of the generated code, set at compile time by the harness.
function(pesto_regression fixture pipeline)
	cmake_parse_arguments(PARSE_ARGV 2 arg "" "TILE" "")
	set(name regression-${fixture}-${pipeline})
	set(tile_args)
	if(DEFINED arg_TILE)
		string(APPEND name -${arg_TILE})
		set(tile_args --tile ${arg_TILE})
	endif()
	pesto_regression_available(available ${name} ${pipeline})
	if(NOT available)
		return()
	endif()
	add_test(
		NAME ${name}
		COMMAND
			${PESTO_TEST_PYTHON} ${PESTO_TEST_HARNESS_DIR}/run_fixture.py --pesto
			$<TARGET_FILE:pesto-cli> --cc ${CMAKE_C_COMPILER} --fixture ${fixture} --pipeline
			${pipeline} ${tile_args} --sanitizers ${PESTO_REGRESSION_SANITIZERS} --source-dir
			${CMAKE_CURRENT_SOURCE_DIR} --work-dir ${PESTO_REGRESSION_ARTIFACT_DIR}/${name}
	)
	set_tests_properties(${name} PROPERTIES LABELS regression TIMEOUT 120 PROCESSORS 4)
endfunction()

foreach(
	fixture IN
	ITEMS pointwise
		  triangle
		  scalar
		  reduction
		  multi_statement
		  stencil
		  guarded
		  negative_bounds
)
	pesto_regression(${fixture} default)
	pesto_regression(${fixture} pluto-like TILE 3)
	pesto_regression(${fixture} pluto-like TILE 64)
	# The same schedules, through the isl IR and back.
	pesto_regression(${fixture} isl-roundtrip)
	pesto_regression(${fixture} pluto-isl-roundtrip TILE 3)
	pesto_regression(${fixture} pluto-isl-roundtrip TILE 64)
endforeach()
foreach(fixture IN ITEMS pointwise triangle)
	pesto_regression(${fixture} hybrid)
	pesto_regression(${fixture} algebraic)
endforeach()
# Accesses with local dimensions: Pluto must keep the dependences through sums[j % 4].
pesto_regression(modulo_access pluto-like TILE 3)
pesto_regression(modulo_access pluto-isl-roundtrip TILE 3)
pesto_regression(guarded_stride codegen)
pesto_regression(guarded_stride isl-roundtrip)
# The skew pass infers where trisolv's statements outside the j loop go (no "substitute"), and
# trapezoidal tiling places them in the tiles.
pesto_regression(trisolv_like skew-tpz)

# The rejections (test/harness/reject.py) run these passes.
pesto_pipeline_available(
	available
	regression-rejections
	PASSES
	pluto
	skew
	param-tiling
	isl-tpz-tiling
	codegen-cloog
)
if(available)
	add_test(
		NAME regression-rejections
		COMMAND
			${PESTO_TEST_PYTHON} ${PESTO_TEST_HARNESS_DIR}/reject.py --pesto
			$<TARGET_FILE:pesto-cli> --source-dir ${CMAKE_CURRENT_SOURCE_DIR} --work-dir
			${PESTO_REGRESSION_ARTIFACT_DIR}/regression-rejections
	)
	set_tests_properties(regression-rejections PROPERTIES LABELS regression TIMEOUT 90)
endif()

add_custom_target(
	check-regressions
	COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure --parallel 8 -L "workflow|regression"
	DEPENDS pesto-cli pesto_gtest
	WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
	VERBATIM
	COMMENT "Running fast compiler correctness regressions"
)

include(${CMAKE_CURRENT_SOURCE_DIR}/benchmarks.cmake)
