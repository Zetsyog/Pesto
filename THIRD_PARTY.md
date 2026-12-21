# Third-party software

Pesto's own code is under the [MIT license](LICENSE). Building it fetches and
links the libraries below, pinned in [cmake/deps.json](cmake/deps.json). Their
license files are in their sources: `build/_deps/<name>-src/` after a build,
`vendor/<name>.tar.gz` in the full source tarball.

## Linked into the `pesto` executable

| Library                         | Pin                    | License                         | How                       |
| ------------------------------- | ---------------------- | ------------------------------- | ------------------------- |
| barvinok                        | `barvinok-0.41.8`      | **GPL v2 or later**             | static, through trahrhe   |
| trahrhe (`trahrhe-blitzcrank`)  | `484c09b`              | MIT                             | static                    |
| Pluto (`Zetsyog/pluto`)         | `78f65fa`              | MIT                             | static                    |
| isl                             | `isl-0.28`             | MIT                             | static                    |
| PolyLib                         | `9822337`              | MIT                             | static                    |
| OpenScop                        | `2f86173` (0.9.8)      | BSD 3-Clause                    | static                    |
| CLooG                           | `059654a`              | LGPL v2.1                       | static                    |
| PipLib                          | `89090bf`              | LGPL v2.1                       | static                    |
| candl                           | `6820f76`              | LGPL v3                         | static                    |
| clan                            | `ea62466`              | LGPL v3                         | static                    |
| muparser                        | `v2.3.5`               | BSD 2-Clause                    | static                    |
| spdlog                          | `v1.17.0`              | MIT                             | static                    |
| nlohmann/json                   | `v3.12.0`              | MIT                             | header-only               |
| GMP                             | system                 | LGPL v3 or GPL v2               | shared                    |
| NTL                             | system                 | LGPL v2.1 or later              | shared (barvinok)         |
| gf2x                            | system                 | GPL v2 or later                 | shared, if NTL uses it    |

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

## What this means for binaries

The MIT license covers pesto's source code. The license of the source does not
change. But barvinok is GPL v2 or later, and it is statically linked into the
`pesto` executable (trahrhe uses it). candl and clan are LGPL v3 and are linked
too, so the combined work can only be redistributed under the **GNU GPL v3 or
later**: with the corresponding source code (pesto and every library above), and
under the GPL for the whole. This concerns the release Docker image and any
packaged binary (for example the Nix package, whose `meta.license` is
`gpl3Plus`), not the source tarball or a build made by the user for their own
use.

What the release artifacts provide:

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

Anyone who redistributes a pesto binary built from another source must do the
same.
