# Examples

Complete CMake projects using pesto as a library. Each one builds on its own (`cmake -S <example>
-B build && cmake --build build`), and the `consumer` tests build them all against the current
sources ([doc/testing.md](../doc/testing.md#consumer-tests)).

| Example                              | Shows                                                                                   |
| ------------------------------------ | --------------------------------------------------------------------------------------- |
| [fetchcontent](fetchcontent)         | pesto with FetchContent: clan, then Pluto through libpesto's `PassManager`              |
| [find_package](find_package)         | the same program against an installed pesto (`-DCMAKE_PREFIX_PATH=<prefix>`)            |
| [polyhedral-only](polyhedral-only)   | isl, OpenScop and PolyLib alone, without libpesto, NTL, bison or flex                   |
| [custom-pass](custom-pass)           | a new pass, outside the pesto tree, in a shared library with a C interface              |

The FetchContent examples fetch pesto's `main` branch: pin a release tag in a real project, or set
`-DFETCHCONTENT_SOURCE_DIR_PESTO=<pesto checkout>` to use local sources. See
[doc/cmake.md](../doc/cmake.md), [doc/polyhedral.md](../doc/polyhedral.md) and
[doc/library.md](../doc/library.md).
