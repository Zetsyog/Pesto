<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/pesto-logo/pesto-banner-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/pesto-logo/pesto-banner-light.svg">
  <img alt="pesto" src="assets/pesto-logo/pesto-banner-light.svg" width="160">
</picture>

# Stability

Pesto follows [semantic versioning](https://semver.org/) from 1.0.0. This page
lists what that promise covers. Within a major version (1.x), what is listed
under "Stable" only changes in backward-compatible ways: new flags, new passes,
new options with defaults that keep the previous behavior. Removing or changing
any of it needs a new major version.

## Stable

### Command line

```text
pesto [options] <input file>
```

| Option                | Meaning                                                    |
| --------------------- | ---------------------------------------------------------- |
| `-c`, `--config FILE` | JSON pipeline; without it, pesto only regenerates the scop |
| `-o`, `--output FILE` | output C file (default: `<input stem>.pesto.c`)            |
| `-i`, `--indent`      | format the generated code with `clang-format`              |
| `--readscop`          | input is an OpenScop file (analysis and dump pipelines)    |
| `-q`, `--quiet`       | only print warnings and errors                             |
| `--debug`             | debug output, keep intermediate files                      |
| `-h`, `--help`        | print the usage                                            |
| `-v`, `--version`     | print the version                                          |

`--quiet` and `--debug` cannot be combined.

The input is a C file with one `#pragma scop` / `#pragma endscop` region. The
output must be a different file, in an existing directory. It is written only
when the whole pipeline succeeded.

### Exit status

- `0`: success, or `--help` / `--version`.
- `1`: any error. The error is printed on stderr, and the output file is not
  written or changed (generated headers may already have been written).

A signal (crash, abort) is always a bug: please report it.

### Configuration format

- The top-level object holds a single key, `passes`: an array of pass objects.
- Each pass object has a `uuid` and that pass's options.
- The pass uuids and options documented in [passes.md](passes.md) and
  [passes/](passes/), with their defaults.
- Validation: unknown keys, wrong types and unknown enum values are errors.
  Later versions may accept new keys and values. They will not start ignoring
  keys that are rejected today.

`param-tiling`'s run-time scheduled tiling (`"skewed-tiles": "scheduled"`, or
`scheduled` in `types`) is experimental: the keys stay accepted, but the code it
generates is not covered by these guarantees.

### Output files

Next to the output file `<dir>/<stem>.c`, depending on the passes:

| File                           | Written by                              | Contents                                    |
| ------------------------------ | --------------------------------------- | ------------------------------------------- |
| `<stem>.trahrhe.<n>.h`         | `param-tiling` (`gen-trahrhe`)          | tile bound functions, one header per domain |
| `<stem>.trahrhe.schedule.n0.h` | `param-tiling`, scheduled tiling        | run-time tile scheduler (experimental)      |
| `<stem>.trahrhe.n0.h`          | `isl-tpz-tiling`                        | trapezoid bound functions                   |
| `<stem>.maxcut.h`              | `isl-tpz-tiling`, `"maxcut": "trahrhe"` | `max_cut_volume()`                          |

The generated C includes these headers. With `isl-tpz-tiling` and the default
`"maxcut": "script"`, it also includes `maxcut.h`, which pesto does not write. A
comment in the generated code gives the `utilities/gen_maxcut.py` command that
produces it for given parameter values.

Tile sizes are set at compile time with the macros `DIV0`, `DIV1`, ... (one per
tiled level, default 8): `gcc -DDIV0=16 -DDIV1=32 ...`. Parallel code uses
OpenMP and needs `-fopenmp`.

The exact text of the generated code (loop shapes, helper names) is not part
of the promise. Only its behavior and the interface above are.

### CMake interface

How other CMake projects use pesto, described in [cmake.md](cmake.md) and
[polyhedral.md](polyhedral.md):

- the targets `pesto::pesto`, `pesto::<library>` for each polyhedral library
  (`isl`, `osl`, `piplib`, `candl`, `clan`, `cloog`, `pluto`, `polylib`,
  `barvinok`, `trahrhe`) and `pesto::iscc`;
- the CMake packages `pesto` and `pesto-polyhedral`, with polyhedral library
  names as components, and the `polyhedral/` project (`SOURCE_SUBDIR polyhedral`);
- the options of [cmake.md](cmake.md#options), with their defaults, and the variables the
  `pesto` package sets (`PESTO_WITH_<LIB>`, `PESTO_BUILD_PASSES`, `PESTO_BUILT_PASSES`).

A target only links what its library needs: new dependencies may appear. Which
fork or revision of a polyhedral library is pinned, and so its API, follows
that library, not pesto's version.

### C++ API of libpesto

The installed headers, `<pesto/...>` (`lib/include/pesto/` in the sources), described in
[library.md](library.md): the bundle, IRs, pass manager and passes, their `Options`, metadata
and by-products, `pipeline::load_pipeline`, `read_source` / `emit_source`, logging, and the
`PESTO_HAS_*` macros of `<pesto/config.hpp>`. The C helpers of
`<pesto/support/*.h>` are installed but not covered (see below).

The headers are C++23: `pesto::pesto` requires `cxx_std_23` of the targets that link it.

The promise is source compatibility: a program that builds against 1.x builds, and behaves the
same, against a later 1.y. A minor release may add:

- classes, functions, overloads, metadata and by-product types;
- `Options` fields, with defaults that keep the previous behavior. Existing fields keep their
  order, so set fields by name, with designated initializers (`{.should_tile_reduction = false}`)
  or by assignment, not by aggregate initialization in field order;
- enumerators to an enum: a `switch` over a pesto enum needs a `default`;
- virtual functions to `pass::IPass` and `ir::IR`, with a default implementation;
- members to classes, and new IR ids.

The isl IR's id `"isl"` and its [schedule contract](schedule-contract.md) are part of this API:
a schedule built by `to-isl` keeps meeting every rule of the contract in 1.x, and a minor release
may add rules that every such schedule already meets.

There is no ABI promise: libpesto is a static library, so rebuild against each release.

The promise is for a libpesto built with every option on. One built without some libraries or
passes lacks their API, as `<pesto/config.hpp>` says; the API it has is the same.

`ParamTilingPass::TilingType::kScheduled` and `ParamTilingPass::SkewedTilesPolicy::kScheduled`
are experimental, as their configuration keys are: they stay accepted, but the code they
generate is not covered.

## Not stable

- **libpesto's implementation**: the sources and headers of `lib/src/` (the pass builders of
  `lib/src/pipeline/` included), which are not installed.
- **The C helpers of `<pesto/support/*.h>`** (`pesto_osl_*`, `pesto_clast_*`, `pesto_isl_*`):
  installed for passes written outside pesto, but they are the internals of the tiling passes
  and may change or go in any release.
- **Log messages**: their wording, levels and format. Use the exit status
  instead of parsing stderr.
- **The test harness and the scripts in `utilities/`** (except the
  `gen_maxcut.py` command line printed in generated code).
- **Build options** of the CMake project, other than the ones listed in
  [cmake.md](cmake.md#options) and the README.

## Known limitations of 1.0

See [release-notes/1.0.0.md](../release-notes/1.0.0.md#known-limitations) for the kernels and
transformations that are rejected or not yet correct.
