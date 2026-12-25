# Third-party software

Pesto's own code is under the [MIT license](LICENSE). Building it fetches and
links the libraries below, pinned in [cmake/deps.json](cmake/deps.json). Their
license files are in their sources: `build/_deps/<name>-src/` after a build,
`vendor/<name>.tar.gz` in the full source tarball.

Which of them a build links depends on its options
([doc/cmake.md](doc/cmake.md#optional-libraries-and-passes)): the "Left out by"
column names the option that removes a library. See
[What a configuration means for binaries](#what-a-configuration-means-for-binaries).

## Linked into the `pesto` executable

| Library                         | Pin                    | License                         | How                        | Left out by                  |
| ------------------------------- | ---------------------- | ------------------------------- | -------------------------- | ---------------------------- |
| barvinok                        | `barvinok-0.41.8`      | **GPL v2 or later**             | static, through trahrhe    | `PESTO_WITH_TRAHRHE=OFF`     |
| trahrhe (`trahrhe-blitzcrank`)  | `v7.1.0`               | MIT                             | static                     | `PESTO_WITH_TRAHRHE=OFF`     |
| PolyLib                         | `9822337`              | MIT                             | static                     | `PESTO_WITH_TRAHRHE=OFF`     |
| Pluto (`Zetsyog/pluto`)         | `6714205`              | MIT                             | static                     | `PESTO_WITH_PLUTO=OFF`       |
| PipLib                          | `89090bf`              | LGPL v2.1                       | static, or shared ¹        | `PESTO_WITH_PLUTO=OFF`       |
| candl                           | `6820f76`              | LGPL v3                         | static, or shared ¹        | `PESTO_WITH_PLUTO=OFF`       |
| CLooG                           | `059654a`              | LGPL v2.1                       | static, or shared ¹        | `PESTO_WITH_CLOOG=OFF`       |
| clan                            | `ea62466`              | LGPL v3                         | static, or shared ¹        | `PESTO_WITH_CLAN=OFF`        |
| isl                             | `isl-0.28`             | MIT                             | static, or shared ¹        | always linked                |
| imath (in isl)                  | `48932bf`              | MIT                             | static, inside isl         | `PESTO_WITH_GMP=ON` ²        |
| OpenScop                        | `2f86173` (0.9.8)      | BSD 3-Clause                    | static, or shared ¹        | always linked                |
| muparser                        | `v2.3.5`               | BSD 2-Clause                    | static                     | `PESTO_WITH_MUPARSER=OFF`    |
| spdlog                          | `v1.17.0`              | MIT                             | static                     | always linked                |
| fmt (in spdlog)                 | bundled with spdlog    | MIT                             | static                     | always linked                |
| nlohmann/json                   | `v3.12.0`              | MIT                             | header-only                | always linked                |
| GMP                             | system                 | LGPL v3 or GPL v2               | shared                     | `PESTO_WITH_GMP=OFF`         |
| NTL                             | system                 | LGPL v2.1 or later              | shared (barvinok)          | `PESTO_WITH_TRAHRHE=OFF`     |
| gf2x                            | system                 | GPL v2 or later                 | shared, if NTL uses it     | `PESTO_WITH_TRAHRHE=OFF`     |
| cddlib                          | system                 | GPL v2 or later                 | shared, if found           | `PESTO_WITH_TRAHRHE=OFF`     |

¹ Shared with `PESTO_SHARED_LGPL=ON`: CLooG, clan, PipLib and candl are built
as shared libraries, and so are isl and OpenScop, which they need. The shared
libraries are installed in `lib/`, next to `bin/pesto`, which finds them there.

² imath is only linked without GMP: with `PESTO_WITH_GMP=OFF`, isl uses imath,
and OpenScop and CLooG use 64-bit integers. Pluto, trahrhe, barvinok and PolyLib
need GMP and are left out. libcddgmp, barvinok's cddlib, is used when found.

## Optional, not linked into `pesto`

Built only when named in `PESTO_POLYHEDRAL_LIBS` (see [doc/polyhedral.md](doc/polyhedral.md#optional-libraries)).

| Library                         | Pin                    | License                         | Redistributed             |
| ------------------------------- | ---------------------- | ------------------------------- | ------------------------- |
| Clay                            | `55535a2`              | LGPL v2.1 or later              | in release tarballs       |
| ChLORe                          | `c2021c1`              | **none (all rights reserved)**  | never: fetched at build   |

## Used but not linked

| Software                    | Use                                         | License        |
| --------------------------- | ------------------------------------------- | -------------- |
| GCC (`gcc -E`)              | preprocessing, run by pesto                 | GPL v3         |
| clang-format                | formatting (`--indent`), run by pesto       | Apache 2.0 with LLVM exception |
| GoogleTest (`v1.18.0`)      | unit tests only                             | BSD 3-Clause   |
| PolyBench/C 4.2.1           | benchmark tests only                        | see its `LICENSE.txt` (BSD-style) |
| NPDP Bench                  | benchmark tests only                        | MIT            |

Running a program does not combine it with pesto: these do not change the
license of a pesto binary.

## What a configuration means for binaries

The MIT license covers pesto's source code, whatever the build. A *binary*
also contains, or is linked with, the libraries above, and redistributing it
means following their licenses too. This concerns the release Docker image and
any packaged binary (for example the Nix package, whose `meta.license` is
`gpl3Plus`), not the source tarball or a build made by the user for their own
use.

| Configuration | Copyleft code in the binary | Terms for redistributing it |
| ------------- | --------------------------- | --------------------------- |
| Default (every option on) | barvinok (GPL), CLooG, PipLib, candl, clan (LGPL), static; GMP, NTL, gf2x, cddlib, shared | the whole, under the **GNU GPL v3 or later**, with its corresponding source (pesto and every library above) |
| `PESTO_WITH_TRAHRHE=OFF` | CLooG, PipLib, candl, clan (LGPL), static; GMP, shared | pesto's code can stay MIT, but the static LGPL libraries require that users can relink the executable with modified versions of them: ship pesto's object files (or its source) with the binary, and the LGPL libraries' source and licenses |
| `PESTO_WITH_TRAHRHE=OFF`, `PESTO_SHARED_LGPL=ON` | CLooG, PipLib, candl, clan, GMP as separate shared libraries | an MIT executable, plus LGPL shared libraries shipped with their licenses and source, which users may replace |
| `PESTO_WITH_GMP=OFF`, `PESTO_SHARED_LGPL=ON` | CLooG and clan as separate shared libraries | the same, with fewer LGPL libraries: no Pluto and no tiling, but C in, code generation (`codegen-cloog`), `skew`, `to-isl` and `to-openscop` |
| `PESTO_WITH_GMP=OFF`, `PESTO_WITH_CLAN=OFF`, `PESTO_BUILD_PASSES=OFF` (or `PESTO_WITH_CLOOG=OFF`) | none | MIT and BSD components only (pesto, isl with imath, OpenScop, spdlog with fmt, nlohmann/json, muparser if on): permissive, provided every component's copyright notice and license text ship with the binary. Such a build generates no code: it is a library, or a command line that reads OpenScop |

In every configuration, the MIT and BSD licenses require their notices in the
binary's documentation: pesto's `LICENSE`, and the license of each MIT or BSD
library it contains.

### Dynamic linking

Linking a library dynamically rather than statically (`PESTO_SHARED_LGPL`):

- **LGPL libraries**: keeps their terms off pesto's own code. The LGPL then
  asks only that the shared libraries ship with their license and source, and
  that users can replace them, which a separate shared library allows by itself.
  Linked statically, an LGPL library asks instead for the means to relink the
  executable.
- **GPL libraries** (barvinok, gf2x, cddlib): changes nothing. The GPL treats
  a program linked with a GPL library, statically or dynamically, as one work:
  to stay out of the GPL, leave them out (`PESTO_WITH_TRAHRHE=OFF`).
- **MIT and BSD libraries**: changes nothing. Their notices ship either way.

### What the release artifacts provide

The release artifacts are built with every option on, under the GPL:

- **Source**: the `pesto-X.Y.Z-full.tar.gz` asset of each GitLab release vendors
  every library above, at the pinned revision, and builds offline. It is the
  corresponding source of the Docker image of the same version.
- **Notices**: the Docker image keeps the licence of pesto and of each library
  linked statically in `/usr/share/doc/pesto/` (`LICENSE`, `THIRD_PARTY.md`,
  `licenses/<library>/`, the GPL v3 text `GPL-3`), as the MIT, BSD and LGPL
  licenses require for binaries. `/usr/share/doc/pesto/SOURCE` says where the
  source is. The image is labelled `org.opencontainers.image.licenses`.
- The image also contains Debian packages (gcc, the C library, GMP, NTL and
  their dependencies). They stay under their own licences, in
  `/usr/share/doc/<package>/copyright`. GMP and NTL are shared libraries, so
  users can replace them.

Anyone who redistributes a pesto binary built from another source, or with
other options, must do the same for what that binary contains.

This page describes what each build links and what the licenses ask in
general. It is not legal advice.
