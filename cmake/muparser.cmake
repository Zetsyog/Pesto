# muparser
message(STATUS "Fetching muparser")

pesto_dep_source_args(muparser _muparser_src)
fetchcontent_declare(
    muparser #
    DOWNLOAD_EXTRACT_TIMESTAMP true #
    EXCLUDE_FROM_ALL
    ${_muparser_src}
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
if(CMAKE_VERSION VERSION_LESS "3.28")
    fetchcontent_getproperties(muparser)
    if(NOT muparser_POPULATED)
        fetchcontent_populate(muparser)
        add_subdirectory(${muparser_SOURCE_DIR} ${muparser_BINARY_DIR} EXCLUDE_FROM_ALL)
    endif()
else()
    fetchcontent_makeavailable(muparser)
endif()
