# Example: an installed pesto, with find_package.
#
# The same program as examples/fetchcontent, against a prefix made by
#
# ~~~
# cmake --install <pesto build> --prefix <prefix>
# ~~~
#
# Configure with -DCMAKE_PREFIX_PATH=<prefix>. See doc/cmake.md.

cmake_minimum_required(VERSION 3.28)
project(pesto_example_find_package LANGUAGES C CXX)

# Components are polyhedral libraries the program uses directly: the configure step fails if the
# installed pesto does not have them.
find_package(pesto 1.0 REQUIRED COMPONENTS clan polylib)

add_executable(optimize ../fetchcontent/main.cpp)
target_compile_features(optimize PRIVATE cxx_std_17)
target_link_libraries(optimize PRIVATE pesto::pesto pesto::clan)
