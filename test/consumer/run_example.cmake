# Configures, builds and runs one project of examples/ (see test/consumer/CMakeLists.txt):
#
# ~~~
# cmake -DSOURCE_DIR=<example> -DBINARY_DIR=<dir> -DRUN=<program> -DCONFIGURE_ARGS=<args>
#       [-DCHECK=<cmake code>] -P run_example.cmake
# ~~~

cmake_host_system_information(RESULT jobs QUERY NUMBER_OF_LOGICAL_CORES)

function(run step)
	execute_process(COMMAND ${ARGN} RESULT_VARIABLE status)
	if(NOT status EQUAL 0)
		message(FATAL_ERROR "${step} failed (${status})")
	endif()
endfunction()

file(REMOVE_RECURSE ${BINARY_DIR})
run(configure
	${CMAKE_COMMAND}
	-S
	${SOURCE_DIR}
	-B
	${BINARY_DIR}
	${CONFIGURE_ARGS}
)
run(build ${CMAKE_COMMAND} --build ${BINARY_DIR} --parallel ${jobs})
run(run ${BINARY_DIR}/${RUN})
if(CHECK)
	cmake_language(EVAL CODE "${CHECK}")
endif()
