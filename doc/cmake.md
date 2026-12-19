# Using pesto from CMake

Pesto can be used from another CMake project as a library: libpesto (the pass manager, the
passes, the IRs) and every polyhedral library it builds (isl, OpenScop, PipLib, candl, clan,
CLooG, Pluto, PolyLib, barvinok, trahrhe). There are three ways to get it:

| Way                                      | When                                              | Example                                                     |
| ---------------------------------------- | ------------------------------------------------- | ----------------------------------------------------------- |
| [FetchContent](#fetchcontent)            | build pesto as part of your project               | [examples/fetchcontent](../examples/fetchcontent)           |
| [find_package](#find_package)            | use a pesto installed with `cmake --install`      | [examples/find_package](../examples/find_package)           |
| [Polyhedral libraries only](#polyhedral-libraries-only) | isl, OpenScop, ... without libpesto | [examples/polyhedral-only](../examples/polyhedral-only)    |

[examples/custom-pass](../examples/custom-pass) shows how to write a new pass outside the pesto
tree, and [library.md](library.md) introduces the C++ API.

Every target is in the `pesto::` namespace, so it cannot clash with a target of your own (or with
a system isl found by another package): link `pesto::pesto`, `pesto::isl`, `pesto::osl`, ...
The list is in [Targets](#targets).

All libraries are static and built with `-fPIC`: they can be linked into executables and into
shared libraries or Python modules.

## FetchContent

```cmake
include(FetchContent)
FetchContent_Declare(
    pesto
    GIT_REPOSITORY https://gitlab.inria.fr/crossett/pesto.git
    GIT_TAG v1.0.0
)
FetchContent_MakeAvailable(pesto)

target_link_libraries(my_tool PRIVATE pesto::pesto)
```

As a subproject, pesto builds libpesto and the polyhedral libraries it needs (isl, OpenScop,
PipLib, candl, CLooG, Pluto, PolyLib, barvinok, trahrhe). It does not build its command line,
its tests or iscc, does not generate install rules, and leaves your project's cache alone
(`BUILD_SHARED_LIBS`, `BUILD_TESTING`, `CMAKE_BUILD_TYPE`). To get more polyhedral libraries,
name them before `FetchContent_MakeAvailable`:

```cmake
set(PESTO_POLYHEDRAL_LIBS clan) # added to what libpesto needs
```

The system requirements are those of the README (GMP and NTL), since libpesto needs barvinok
and trahrhe. Use [the polyhedral libraries only](#polyhedral-libraries-only) to
avoid them.

To build pesto from a local checkout instead of the git repository, set
`FETCHCONTENT_SOURCE_DIR_PESTO=<path to pesto>`.

## find_package

Install pesto (here into `~/opt/pesto`):

```bash
cmake -B build
cmake --build build -j
cmake --install build --prefix ~/opt/pesto
```

The prefix then holds the `pesto` command, `libpesto.a` and its headers, the polyhedral libraries
(`libpesto_<name>.a`) with their headers, spdlog and muparser, and two CMake packages:
`pesto` and `pesto-polyhedral`. Use them with:

```cmake
find_package(pesto 1.0 REQUIRED)
target_link_libraries(my_tool PRIVATE pesto::pesto)
```

and `-DCMAKE_PREFIX_PATH=~/opt/pesto`. The package finds GMP (pkg-config), NTL, Threads and
cddlib again on the consumer's system, as the build did.

Components are polyhedral library names. The configure step fails unless the package holds
them:

```cmake
find_package(pesto 1.0 REQUIRED COMPONENTS clan polylib)
```

`PESTO_POLYHEDRAL_LIBS` lists the polyhedral libraries the package holds.

The package version follows pesto's: `find_package(pesto 1.0)` accepts any 1.x.

## Polyhedral libraries only

The polyhedral libraries are built by `polyhedral/`, a CMake project of its own
(`pesto-polyhedral`). It does not need libpesto, spdlog, muparser or nlohmann_json, and builds
only the libraries asked for, with those they need. See [polyhedral.md](polyhedral.md).

```cmake
FetchContent_Declare(
    pesto
    GIT_REPOSITORY https://gitlab.inria.fr/crossett/pesto.git
    GIT_TAG v1.0.0
    SOURCE_SUBDIR polyhedral
)
set(PESTO_POLYHEDRAL_LIBS isl osl polylib)
FetchContent_MakeAvailable(pesto)

target_link_libraries(my_tool PRIVATE pesto::isl pesto::osl pesto::polylib)
```

The same project can be installed alone (`cmake -S polyhedral -B build-polyhedral`, then
`cmake --install`) and used with `find_package(pesto-polyhedral REQUIRED COMPONENTS isl osl)`.
Within pesto's own build, `-DPESTO_BUILD_LIB=OFF` does the same.

## Options

The defaults depend on whether pesto is the top-level project (`cmake -S <pesto>`) or a
subproject (FetchContent, `add_subdirectory`).

| Option                       | Top-level | Subproject | Meaning                                                                                            |
| ---------------------------- | --------- | ---------- | -------------------------------------------------------------------------------------------------- |
| `PESTO_BUILD_LIB`            | `ON`      | `ON`       | build libpesto; `OFF` builds only the polyhedral libraries                                         |
| `PESTO_BUILD_CLI`            | `ON`      | `OFF`      | build the `pesto` command (needs `PESTO_BUILD_LIB`)                                                |
| `PESTO_BUILD_TESTS`          | `ON`      | `OFF`      | configure the test suite (needs `PESTO_BUILD_CLI` and iscc)                                        |
| `PESTO_INSTALL`              | `ON`      | `OFF`      | generate the install rules: command, libraries, headers, CMake packages                            |
| `PESTO_POLYHEDRAL_LIBS`      | `all`     | empty      | polyhedral libraries to build besides those libpesto and the CLI need (`all`, or a list)           |
| `PESTO_BUILD_ISCC`           | = CLI     | `OFF`      | build iscc, barvinok's calculator (target `pesto::iscc`), when barvinok is built                   |
| `PESTO_USE_SYSTEM_<LIB>`     | `OFF`     | `OFF`      | use a system copy of `<LIB>`: `OSL`, `PIPLIB`, `CANDL`, `CLAN`, `CLOOG`, `POLYLIB`, `BARVINOK` (see [polyhedral.md](polyhedral.md#system-libraries)) |
| `PESTO_VENDOR_DIR`           | `vendor/` | `vendor/`  | directory of vendored source archives ([releasing.md](releasing.md#the-full-source-tarball))       |
| `PESTO_ENABLE_SANITIZERS`    | `OFF`     | `OFF`      | build pesto's own targets with ASan and UBSan                                                      |

The test options (`PESTO_ENABLE_BENCH_REGRESSIONS`, `PESTO_BENCH_*`, `PESTO_ENABLE_BENCHMARKS`)
are described in the README.

Set an option before `FetchContent_MakeAvailable` with `set(<option> <value>)`, or on the
command line with `-D<option>=<value>`.

## Targets

| Target            | Library                                                      | Built for libpesto |
| ----------------- | ------------------------------------------------------------ | ------------------ |
| `pesto::pesto`    | libpesto: pass manager, passes, IRs (C++23)                  |                    |
| `pesto::isl`      | isl (the isl-for-pluto fork)                                 | yes                |
| `pesto::osl`      | OpenScop                                                     | yes                |
| `pesto::piplib`   | PipLib (64-bit integers)                                     | yes                |
| `pesto::candl`    | candl                                                        | yes                |
| `pesto::cloog`    | CLooG (isl backend)                                          | yes                |
| `pesto::pluto`    | Pluto (libpluto)                                             | yes                |
| `pesto::polylib`  | PolyLib (GMP)                                                | yes                |
| `pesto::barvinok` | barvinok                                                     | yes                |
| `pesto::trahrhe`  | trahrhe                                                      | yes                |
| `pesto::clan`     | clan                                                         | for the CLI only   |
| `pesto::iscc`     | iscc, barvinok's calculator (executable)                     | for the tests only |

`pesto::pesto` links the libraries marked "yes" publicly: a target that links it can include
their headers. The table in [polyhedral.md](polyhedral.md#the-libraries) gives each library's
headers, pinned version and manual.

The CMake interface (these targets, the packages and their components, the options above) is
covered by pesto's stability promise ([stability.md](stability.md)). The C++ API of libpesto is
not yet.
