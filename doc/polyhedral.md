# The polyhedral libraries

Pesto builds the polyhedral libraries it uses from pinned sources, with its own CMake files: no
autotools, no system packages of them. They live in [polyhedral/](../polyhedral), a CMake
project of its own (`pesto-polyhedral`), so they can be used without pesto. To use them from
pesto's own build or from libpesto, see [cmake.md](cmake.md).

## Using them without pesto

`polyhedral/` needs only GMP (and pkg-config) plus what the chosen libraries need (see
[The libraries](#the-libraries)). Pick the libraries with `PESTO_POLYHEDRAL_LIBS`: the libraries
they need are added, the others are not fetched or configured. For example, `candl` brings
`osl` and `piplib`.

From another project, with FetchContent ([examples/polyhedral-only](../examples/polyhedral-only)):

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

Or built and installed on its own:

```bash
cmake -S polyhedral -B build-polyhedral -DPESTO_POLYHEDRAL_LIBS="isl;osl;polylib"
cmake --build build-polyhedral -j
cmake --install build-polyhedral --prefix ~/opt/polyhedral
```

```cmake
find_package(pesto-polyhedral 1.0 REQUIRED COMPONENTS isl osl polylib)
target_link_libraries(my_tool PRIVATE pesto::isl pesto::osl pesto::polylib)
```

The package's components are library names; `PESTO_POLYHEDRAL_LIBS` lists the libraries it
holds.

Configured on its own, `polyhedral/` builds every library by default (`PESTO_POLYHEDRAL_LIBS=all`),
except the [optional ones](#optional-libraries), and generates install rules (`PESTO_INSTALL`). As
a subproject, it builds everything unless `PESTO_POLYHEDRAL_LIBS` says otherwise, and generates no
install rules. `PESTO_BUILD_ISCC` (default: on when top-level) also builds barvinok's `iscc`
calculator (`pesto::iscc`) when barvinok is built.

`PESTO_WITH_GMP=OFF` builds without GMP: isl with imath (MIT, the `imath` pin), OpenScop and CLooG
with 64-bit integers. PolyLib, Pluto, barvinok and trahrhe need GMP: `all` leaves them out, and
naming one fails. The package sets `PESTO_WITH_GMP`.

`PESTO_POLYHEDRAL_SHARED` lists libraries to build as shared libraries (`libpesto_<name>.so`),
with everything they need, so that a library is never both inside a shared one and linked
statically beside it. trahrhe, built by its own project, stays static. Their version is pesto's.

## The libraries

Every library is the static library `libpesto_<name>.a`, target `pesto::<name>`. The target
carries its include directories, compile requirements and dependencies.

| Target            | Library                            | Pinned source                                                               | Version         | Include                       | Needs                  | Build requirements              |
| ----------------- | ---------------------------------- | --------------------------------------------------------------------------- | --------------- | ----------------------------- | ---------------------- | ------------------------------- |
| `pesto::isl`      | isl                                | [isl](https://repo.or.cz/isl.git)                                           | 0.28            | `<isl/set.h>`, ...            |                        | GMP                             |
| `pesto::osl`      | OpenScop                           | [periscop/openscop](https://github.com/periscop/openscop)                   | 0.9.8 `2f86173` | `<osl/osl.h>`                 |                        | GMP                             |
| `pesto::piplib`   | PipLib, 64-bit integers            | [periscop/piplib](https://github.com/periscop/piplib)                       | `89090bf`       | `<piplib/piplib64.h>`         |                        |                                 |
| `pesto::polylib`  | PolyLib, GMP integers              | [vincentloechner/polylib](https://github.com/vincentloechner/polylib)       | `9822337`       | `<polylib/polylibgmp.h>`      |                        | GMP, threads                    |
| `pesto::candl`    | candl, dependence analysis         | [periscop/candl](https://github.com/periscop/candl)                         | 0.6.3 `6820f76` | `<candl/candl.h>`             | osl, piplib            |                                 |
| `pesto::clan`     | clan, SCoP extraction from C       | [periscop/clan](https://github.com/periscop/clan)                           | 0.9.0 `ea62466` | `<clan/clan.h>`               | osl                    | bison, flex                     |
| `pesto::cloog`    | CLooG, isl backend                 | [periscop/cloog](https://github.com/periscop/cloog)                         | 0.21.1 `059654a` | `<cloog/isl/cloog.h>`        | isl, osl               | GMP                             |
| `pesto::pluto`    | Pluto (libpluto), pesto's fork     | [Zetsyog/pluto](https://github.com/Zetsyog/pluto)                           | `6714205`       | `<pluto/pluto.h>`             | isl, osl, candl, piplib |                                |
| `pesto::barvinok` | barvinok, counting and summation   | [barvinok](https://repo.or.cz/barvinok.git)                                 | 0.41.8          | `<barvinok/barvinok.h>`       | isl, polylib           | NTL; cddlib when found          |
| `pesto::trahrhe`  | trahrhe, tile bounds (pesto's fork) | [crossett/trahrhe-blitzcrank](https://gitlab.inria.fr/crossett/trahrhe-blitzcrank) | `484c09b` | `<trahrhe/trahrhe.h>`    | barvinok               |                                 |
| `pesto::clay`     | Clay, loop transformations on OpenScop (optional) | [periscop/clay](https://github.com/periscop/clay)            | 0.0.1 `55535a2` | `<clay/clay.h>`               | osl                    | bison, flex                     |
| `pesto::chlore`   | ChLORe, recovers Clay scripts, C++ API (optional) | [ftynse/chlore](https://github.com/ftynse/chlore)            | `c2021c1`       | `<chlore/chlore.h>`           | osl, clay, cloog       |                                 |

The pins are in [cmake/deps.json](../cmake/deps.json), and each library's build in
`polyhedral/<name>/CMakeLists.txt`, which says which variant is built (for example PipLib's
64-bit one, CLooG's isl backend). trahrhe is the exception: it is a CMake project, and
`polyhedral/` adds it as a subproject with its own build (the library only, linked to
`pesto::barvinok`). The licenses are in
[THIRD_PARTY.md](../THIRD_PARTY.md).

libpesto links isl, OpenScop, CLooG, Pluto, PolyLib and trahrhe publicly (and so, through them,
PipLib, candl and barvinok), and clan privately, for `pesto::read_source()`. PolyLib is linked
even though libpesto's own code does not use it yet: it is part of what every pesto user can rely
on, in passes and in programs using the `pesto` package, when trahrhe brings it. Only isl and
OpenScop are always there: the others follow the `PESTO_WITH_<LIB>` switches of pesto's build
([cmake.md](cmake.md#optional-libraries-and-passes)), and pesto asks `polyhedral/` for those only.

### Optional libraries

clay and chlore are not part of `all` and pesto does not use them: they are built only when
named, for example `-DPESTO_POLYHEDRAL_LIBS="clay;chlore"`, or `"all;chlore"` for everything.
Only their libraries are built, not their command lines. clay is built as upstream builds it,
with `CLAN_LINKED`, `CANDL_LINKED` and `CLOOG_LINKED` defined for its users, because they change
`struct clay_options`. It does not link candl, clan or CLooG, since only its command line calls
them.

chlore has no license, so it cannot be redistributed. Its pin is marked `noVendor`: release
tarballs do not ship it, and building it always fetches it from GitHub.

## System libraries

The libraries pinned from their upstream repositories can come from the system instead:
`-DPESTO_USE_SYSTEM_<LIB>=ON`, for `OSL`, `PIPLIB`, `CANDL`, `CLAN`, `CLOOG`, `POLYLIB` and
`BARVINOK`.
The system copy becomes the imported target `pesto::<lib>`, so nothing else changes. It is
looked for in the default paths and `CMAKE_PREFIX_PATH`, or given with
`PESTO_SYSTEM_<LIB>_INCLUDE_DIR` and `PESTO_SYSTEM_<LIB>_LIBRARY`:

| Library  | Header looked for        | Library names          |
| -------- | ------------------------ | ---------------------- |
| osl      | `osl/osl.h`              | `osl`                  |
| piplib   | `piplib/piplib64.h`      | `piplib_dp`, `piplib64` |
| candl    | `candl/candl.h`          | `candl`                |
| clan     | `clan/clan.h`            | `clan`                 |
| cloog    | `cloog/isl/cloog.h`      | `cloog-isl`            |
| polylib  | `polylib/polylibgmp.h`   | `polylibgmp`           |
| barvinok | `barvinok/barvinok.h`    | `barvinok`             |

The installed `pesto-polyhedral` package records the paths of the system copies and finds them
there again.

The others have no such switch:

- **isl** is shared by Pluto, CLooG, barvinok and pesto, which must all use the same one;
- **Pluto** and **trahrhe** are forks with changes pesto relies on.

A system copy must be compatible with the libraries built from pins. In particular, a system
CLooG or barvinok is linked with an isl of its own: unless that isl is the same
release (0.28), the program ends up with two isl libraries, and isl objects passed from one to the
other break. barvinok from the system also means no `iscc`.

## Adding a library

1. Pin its sources in [cmake/deps.json](../cmake/deps.json): an entry with `git` and `rev` (or
   `url` for an archive), then `utilities/update_dep.sh <name>` to fill in its Nix hash (see
   [Updating a dependency](releasing.md#updating-a-dependency)). CMake and `flake.nix` both read
   it.
2. Write `polyhedral/<name>/CMakeLists.txt` from the upstream `Makefile.am` and
   `configure.ac`. The sources are in `${PESTO_DEP_SOURCE_DIR}`. Use the helpers of
   [polyhedral/cmake/common.cmake](../polyhedral/cmake/common.cmake):
   `pesto_dep_sources(<var> <dir> <files>...)`, `pesto_dep_library(<name> <sources>...)` (creates
   `pesto_<name>` and `pesto::<name>`, installed and exported),
   `pesto_dep_public_headers(<name> <dirs>...)` (the include directories whose `*.h` are
   installed), and link the other libraries by their `pesto::` names.
3. In [polyhedral/CMakeLists.txt](../polyhedral/CMakeLists.txt), add the library to
   `PESTO_POLYHEDRAL_ALL_LIBS` (after the libraries it needs), or to
   `PESTO_POLYHEDRAL_OPTIONAL_LIBS` if pesto does not use it, and set `_pesto_needs_<name>`.
4. If the package must find something again (like NTL for barvinok), add it to
   [pesto-polyhedralConfig.cmake.in](../polyhedral/cmake/pesto-polyhedralConfig.cmake.in).
5. Add it to the table above and to [THIRD_PARTY.md](../THIRD_PARTY.md).

`ctest -L consumer` (see [testing.md](testing.md#consumer-tests)) checks that the libraries still
build and install for other projects.
