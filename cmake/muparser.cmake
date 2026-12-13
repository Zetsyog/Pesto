# muparser
message(STATUS "Fetching muparser")

pesto_dep_source_args(muparser _muparser_src)
FetchContent_Declare(
	muparser #
	DOWNLOAD_EXTRACT_TIMESTAMP true #
	EXCLUDE_FROM_ALL ${_muparser_src}
)
set(ENABLE_SAMPLES
	off
	CACHE BOOL "" FORCE
)
set(BUILD_SHARED_LIBS
	off
	CACHE BOOL "" FORCE
)
set(BUILD_TESTING
	off
	CACHE BOOL "" FORCE
)

dump_cmake_variables("muparser.*")
FetchContent_MakeAvailable(muparser)
