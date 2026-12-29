# Using pesto from CMake

Pesto can be used from another CMake project as a library: libpesto (the pass manager, the
passes, the IRs) and every polyhedral library it builds (isl, OpenScop, PipLib, candl, clan,
CLooG, Pluto, PolyLib, barvinok, trahrhe). There are three ways to get it:

| Way                                      | When                                              | Example                                                     |
| ---------------------------------------- | ------------------------------------------------- | ----------------------------------------------------------- |
| [FetchContent](#fetchcontent)            | build pesto as part of your project               | [examples/fetchcontent](../examples/fetchcontent)           |
| [find_package](#find_package)            | use a pesto installed with `cmake --install`      | [examples/find_package](../examples/find_package)           |
| [Polyhedral libraries only](#polyhedral-libraries-only) | isl, OpenScop, ... without libpesto | [examples/polyhedral-only](../examples/polyhedral-only)    |

Any of them can leave out the optional libraries, and the passes that need them: see
[Optional libraries and passes](#optional-libraries-and-passes).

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
and trahrhe. Set `PESTO_WITH_TRAHRHE` to `OFF` to do without NTL (see
[Optional libraries and passes](#optional-libraries-and-passes)), or use
[the polyhedral libraries only](#polyhedral-libraries-only).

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

`PESTO_POLYHEDRAL_LIBS` lists the polyhedral libraries the package holds. `PESTO_WITH_<LIB>`,
`PESTO_BUILD_PASSES` and `PESTO_BUILT_PASSES` (the uuids of the passes) say what libpesto was built
with.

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

## Optional libraries and passes

libpesto always needs isl and OpenScop. Every other library can be left out: it is then neither
fetched, built nor linked, and the passes that need it are not built. This keeps a library that
fails to build on your system, or that you have no use for, out of the way.

| Option                | Builds                                     | Needed by                                                              |
| --------------------- | ------------------------------------------ | ---------------------------------------------------------------------- |
| `PESTO_WITH_CLAN`     | clan                                       | `pesto::read_source()`, so the command's C input (OpenScop input stays) |
| `PESTO_WITH_CLOOG`    | CLooG                                      | the clast IR, and every pass that generates code or tiles              |
| `PESTO_WITH_PLUTO`    | Pluto, candl, PipLib                       | `PlutoWrapper`, the `pluto` pass                                       |
| `PESTO_WITH_TRAHRHE`  | trahrhe, barvinok, PolyLib, iscc           | the `param-tiling` and `isl-tpz-tiling` passes                         |
| `PESTO_WITH_MUPARSER` | muparser                                   | the `match` pass                                                       |
| `PESTO_WITH_GMP`      | GMP integers in isl, OpenScop and CLooG    | Pluto, trahrhe (forced off without GMP)                                |
| `PESTO_BUILD_PASSES`  |                                            | every pass: `OFF` builds the core of libpesto only (IRs, pass manager, pipelines, `emit_source()`) |

They are all `ON` by default. `PESTO_WITH_CLOOG`, `PESTO_WITH_PLUTO`, `PESTO_WITH_TRAHRHE` and
`PESTO_WITH_MUPARSER` default to the value of `PESTO_BUILD_PASSES`, so that
`-DPESTO_BUILD_PASSES=OFF` alone builds the smallest libpesto, with isl, OpenScop and clan.
`-DPESTO_WITH_CLAN=OFF` drops clan too.

What each pass needs:

| Pass                                                            | Needs                    |
| --------------------------------------------------------------- | ------------------------ |
| `dump-osl`, `param-context`, `skew`, `to-isl`, `to-openscop`    |                          |
| `match`                                                         | muparser                 |
| `codegen-clast`, `codegen-cloog`, `clast-custom-vec-pragma`     | CLooG                    |
| `pluto`                                                         | Pluto, CLooG             |
| `param-tiling`, `isl-tpz-tiling`                                | trahrhe, CLooG           |

Configure prints the passes it builds and those it leaves out. A pipeline that names a pass left
out is rejected with the switches that build it:

```text
Pass 'pluto' was not built in this pesto: configure with PESTO_WITH_PLUTO=ON
```

The command line has no default pipeline without `codegen-cloog`, and reads OpenScop only
(`--readscop`) without clan.

In C++, `<pesto/config.hpp>` says what the library was built with: `PESTO_HAS_CLAN`,
`PESTO_HAS_CLOOG`, `PESTO_HAS_PLUTO`, `PESTO_HAS_TRAHRHE`, `PESTO_HAS_MUPARSER`,
`PESTO_HAS_PASSES`, and `PESTO_HAS_PASS_<NAME>` for each pass (`PESTO_HAS_PASS_TPZ_TILING` for
`TpzTilingPass`), each `1` or `0`. Only the headers of what was built are installed, and
`<pesto/pesto.hpp>` includes those.

The test suite leaves out the cases whose passes were not built, and configure says how many.

Without GMP (`-DPESTO_WITH_GMP=OFF`), isl uses imath, its bundled MIT integer library (fetched as
the `imath` pin), and OpenScop and CLooG use 64-bit integers: code generation still works, on
programs whose coefficients and bounds fit in 64 bits. Pluto and trahrhe need GMP, so
`PESTO_WITH_PLUTO` and `PESTO_WITH_TRAHRHE` are then off whatever their value.
`PESTO_HAS_GMP` says which integers a libpesto has.

`-DPESTO_SHARED_LGPL=ON` builds the LGPL libraries (CLooG, clan, PipLib, candl) as shared
libraries, with isl and OpenScop, which they need, instead of static ones. The `pesto` command
links them dynamically, and finds them in `../lib` once installed. Within `polyhedral/`,
`PESTO_POLYHEDRAL_SHARED` lists the libraries to build shared, for any of them but trahrhe.
[THIRD_PARTY.md](../THIRD_PARTY.md#what-a-configuration-means-for-binaries) explains what these
two options change for redistributing a binary.

A build directory configured before these options may hold `PESTO_POLYHEDRAL_LIBS=all`, which
builds every library anyway: configure it once with `-DPESTO_POLYHEDRAL_LIBS=` (configure warns).

## Options

The defaults depend on whether pesto is the top-level project (`cmake -S <pesto>`) or a
subproject (FetchContent, `add_subdirectory`).

| Option                       | Top-level | Subproject | Meaning                                                                                            |
| ---------------------------- | --------- | ---------- | -------------------------------------------------------------------------------------------------- |
| `PESTO_BUILD_LIB`            | `ON`      | `ON`       | build libpesto; `OFF` builds only the polyhedral libraries                                         |
| `PESTO_BUILD_CLI`            | `ON`      | `OFF`      | build the `pesto` command (needs `PESTO_BUILD_LIB`)                                                |
| `PESTO_BUILD_TESTS`          | `ON`      | `OFF`      | configure the test suite (needs `PESTO_BUILD_CLI`, and iscc with `PESTO_WITH_TRAHRHE`)             |
| `PESTO_INSTALL`              | `ON`      | `OFF`      | generate the install rules: command, libraries, headers, CMake packages                            |
| `PESTO_BUILD_PASSES`         | `ON`      | `ON`       | build the passes ([Optional libraries and passes](#optional-libraries-and-passes))                 |
| `PESTO_WITH_<LIB>`           | `ON`      | `ON`       | build libpesto with `CLAN`, `CLOOG`, `PLUTO`, `TRAHRHE`, `MUPARSER` or `GMP` ([Optional libraries and passes](#optional-libraries-and-passes)) |
| `PESTO_SHARED_LGPL`          | `OFF`     | `OFF`      | build CLooG, clan, PipLib and candl (with isl and OpenScop) as shared libraries                    |
| `PESTO_POLYHEDRAL_LIBS`      | empty     | empty      | polyhedral libraries to build besides those libpesto needs (`all`, or a list); `all` without libpesto |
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
| `pesto::isl`      | isl                                                          | yes                |
| `pesto::osl`      | OpenScop                                                     | yes                |
| `pesto::piplib`   | PipLib (64-bit integers)                                     | `PESTO_WITH_PLUTO` |
| `pesto::candl`    | candl                                                        | `PESTO_WITH_PLUTO` |
| `pesto::cloog`    | CLooG (isl backend)                                          | `PESTO_WITH_CLOOG` |
| `pesto::pluto`    | Pluto (libpluto)                                             | `PESTO_WITH_PLUTO` |
| `pesto::polylib`  | PolyLib (GMP)                                                | `PESTO_WITH_TRAHRHE` |
| `pesto::barvinok` | barvinok                                                     | `PESTO_WITH_TRAHRHE` |
| `pesto::trahrhe`  | trahrhe                                                      | `PESTO_WITH_TRAHRHE` |
| `pesto::clan`     | clan                                                         | `PESTO_WITH_CLAN`, privately |
| `pesto::iscc`     | iscc, barvinok's calculator (executable)                     | for the tests only |

`pesto::pesto` links the libraries it is built with publicly, but clan: a target that links it
can include their headers. The table in [polyhedral.md](polyhedral.md#the-libraries) gives each library's
headers, pinned version and manual.

The CMake interface (these targets, the packages and their components, the options above) is
covered by pesto's stability promise ([stability.md](stability.md)). The C++ API of libpesto is
not yet.
