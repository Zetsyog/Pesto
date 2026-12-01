# Changelog

All notable changes to pesto are listed here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and pesto follows
[semantic versioning](https://semver.org/): what the version number covers is
described in [doc/stability.md](doc/stability.md).

Per-commit release notes are generated for each GitLab release by
`utilities/release/release_notes.sh`.

## [1.0.0] - unreleased

First stable release.

### Features

- Source-to-source polyhedral optimization of C: one `#pragma scop` region per
  file, transformed by a pipeline of passes described in a JSON configuration.
  Without a configuration, pesto regenerates the scop through CLooG unchanged.
- Passes (see [doc/passes.md](doc/passes.md)):
  - `pluto`: Pluto scheduling, tiling and OpenMP parallelization, with a
    legality check of the produced schedule;
  - `param-tiling`: parametric tiling (algebraic, rectangular, last-dimension
    rectangular, and run-time scheduled tiling for skewed tiles), with tile
    sizes chosen at compile time and tile bounds computed by trahrhe;
  - `isl-tpz-tiling`: trapezoidal tiling of stencil-like kernels, optionally
    after a user-given `skew`;
  - `param-context`, `match`, `clast-custom-vec-pragma`, `codegen-clast`,
    `codegen-cloog`, `dump-osl`.
- Command line: `--config`, `--output`, `--indent`, `--readscop`, `--quiet`,
  `--debug`, `--help`, `--version`. Failures exit with status 1, and the output
  file is only written after a successful run.

### Build and distribution

- CMake builds every polyhedral dependency (isl, PolyLib, PipLib, OpenScop,
  candl, clan, CLooG, Pluto, barvinok, trahrhe) from pinned sources;
  `cmake --install` installs a working `pesto` command.
- Requires CMake 3.28 or newer. With CMake 3.28 and 3.29, the first configure
  is slower and also clones the dependencies' git submodules, which pesto does
  not use; vendored builds are not affected.
- Offline builds from the `-full` source tarball, which vendors every dependency.
- Nix flake (`nix build`, `nix run`), and Docker images for CI and releases.
- Tag-triggered GitLab release pipeline (see [doc/releasing.md](doc/releasing.md)).

### Tests

- Unit tests (GoogleTest) and CLI workflow tests.
- Synthetic fixture regressions: every fixture through every pipeline, at many
  sizes, thread counts and tile sizes, compiled with ASan/UBSan, outputs compared
  exactly with the original program.
- PolyBench/C 4.2.1 and NPDP benchmark regressions for an allowlist of
  (kernel, pipeline) pairs, and a probe of every pair
  (see [doc/testing.md](doc/testing.md)).

### Changed in the run-up to 1.0

- Configurations are validated strictly: unknown keys, values of the wrong type
  and unknown enum values are errors naming the pass and the option. They were
  warnings before, and the option fell back to its default. The top-level
  `options` object (for example `"input-format"`) is no longer accepted: it was
  never read.
- The Pluto option is `find_tile_sizes`. `find-tile-sizes` was silently
  ignored.
- `param-tiling` writes the run-time schedule header next to the output file
  instead of going through a `schedule.h` in the current directory. Concurrent
  runs no longer race on that file, and every statement group gets its
  scheduling function, not only the last one.
- Pluto's per-loop dependence diagnostics are now logged at debug level.

### Fixed

- Wrong parallel code when Pluto found no parallel loop: pesto's own fallback
  took a statement-ordering dimension for a parallel loop and ran the whole
  scop in parallel (PolyBench durbin).
- `isl-tpz-tiling` accepted scops whose dependences leave the trapezoidal cone
  when the outer loop carries no dependence (PolyBench mvt, wrong results). They
  are now rejected.
- `isl-tpz-tiling` aborted (`isl_ctx not freed`) instead of failing cleanly when
  it rejected a scop (PolyBench nussinov, trisolv).
- `param-tiling` produced code that did not compile (undefined `SCHEDULE_ALLOC`
  or `_g0_id0_init_tiles`) for skewed tiles over a single tiled loop. Such
  scops are now rejected with an error.

### Known limitations

These come from the benchmark probe (see [doc/testing.md](doc/testing.md#known-issues-probe-of-2026-11-30)).
Allowlisted pairs pass. The others fail cleanly with an error, except for the
first item.

- **Wrong results**: algebraic and hybrid tiling of PolyBench lu and cholesky
  and NPDP counting_im and zuker, for every tile size, even with one thread.
  Avoid parameter tiling on these kernels.
- Trapezoidal tiling rejects kernels whose dependences do not fit its cone
  (most non-stencil kernels, PolyBench nussinov and trisolv).
- Parameter tiling rejects skewed tiles over a single tiled loop (PolyBench
  trisolv, NPDP mcm, nw, sw and triang).
- Slow transforms (more than 300 s): algebraic and hybrid tiling of PolyBench
  fdtd-2d and heat-3d, and of NPDP sw3d. floyd-warshall is correct but slow on
  large sizes.
- PolyBench adi cannot be parsed by clan (`(DATA_TYPE)_PB_N` cast).
- NPDP mcc: algebraic and hybrid tiling crash inside trahrhe, which splits a
  set string at every `:` and so breaks on `exists (e0 : ...)` constraints.
  With that fixed in trahrhe, the transform runs but takes more than 300 s.
- PolyBench symm, ludcmp and durbin: parameter tiling finds nothing to tile
  (correct but untiled code).
