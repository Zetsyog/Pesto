# Third-party software

Pesto's own code is under the [MIT license](LICENSE). Building it fetches and
links the libraries below, pinned in [cmake/deps.cmake](cmake/deps.cmake). Their
license files are in their sources: `build/_deps/<name>-src/` after a build,
`vendor/<name>.tar.gz` in the full source tarball.

## Linked into the `pesto` executable

| Library                         | Pin                    | License                         | How                       |
| ------------------------------- | ---------------------- | ------------------------------- | ------------------------- |
| barvinok                        | `barvinok-0.41.8`      | **GPL v2 or later**             | static, through trahrhe   |
| trahrhe (`trahrhe-blitzcrank`)  | `57793fa`              | MIT                             | static                    |
| Pluto (`pluto-openscop`)        | `dacbfd9`              | MIT                             | static                    |
| isl (`isl-for-pluto`)           | `0114734`              | MIT                             | static                    |
| PolyLib                         | `9822337`              | MIT                             | static                    |
| OpenScop                        | `2f86173` (0.9.8)      | BSD 3-Clause                    | static                    |
| CLooG                           | `059654a`              | LGPL v2.1                       | static                    |
| PipLib                          | `89090bf`              | LGPL v2.1                       | static                    |
| candl                           | `6820f76`              | LGPL v3                         | static                    |
| clan                            | `cc91138`              | LGPL v3                         | static                    |
| muparser                        | `v2.3.5`               | BSD 2-Clause                    | static                    |
| spdlog                          | `v1.17.0`              | MIT                             | static                    |
| nlohmann/json                   | `v3.11.3`              | MIT                             | header-only               |
| GMP                             | system                 | LGPL v3 or GPL v2               | shared                    |
| NTL                             | system                 | LGPL v2.1 or later              | shared (barvinok)         |

## Used but not linked

| Software                    | Use                                         | License        |
| --------------------------- | ------------------------------------------- | -------------- |
| Maxima                      | run by trahrhe while pesto runs             | GPL v2         |
| GCC (`gcc -E`)              | preprocessing, run by pesto                 | GPL v3         |
| clang-format                | formatting (`--indent`), run by pesto       | Apache 2.0 with LLVM exception |
| GoogleTest                  | unit tests only                             | BSD 3-Clause   |
| PolyBench/C 4.2.1           | benchmark tests only                        | see its `LICENSE.txt` (BSD-style) |
| NPDP Bench                  | benchmark tests only                        | MIT            |

## What this means for binaries

The MIT license covers pesto's source code. The license of the source does not
change. But barvinok is GPL v2 or later, and it is statically linked into the
`pesto` executable (trahrhe uses it). A `pesto` binary is therefore a combined
work that can only be redistributed under the terms of the GPL: with the
corresponding source code (pesto and every library above), and under the GPL
for the whole. This concerns the release Docker image and any packaged binary
(for example the Nix package), not the source tarball or a build made by the
user for their own use.

The release artifacts provide that source: the full source tarball vendors every
library, and the Docker image keeps the sources it was built from under
`/pesto/build/_deps/`.
