<picture>
  <source media="(prefers-color-scheme: dark)" srcset="doc/assets/pesto-logo/pesto-banner-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="doc/assets/pesto-logo/pesto-banner-light.svg">
  <img alt="pesto" src="doc/assets/pesto-logo/pesto-banner-light.svg" width="320">
</picture>

# Pesto &#x1F90C;

[![pipeline status](https://gitlab.inria.fr/crossett/pesto/badges/main/pipeline.svg?key_text=Build+and+Test+(main)&key_width=150)](https://gitlab.inria.fr/crossett/pesto/-/commits/main)

Polyhedral Extensible loop-neST Optimizer (PESTO)

```bash
pesto [-c,--config <pipeline.json>] [-o,--output <file>] [-i,--indent] [-q,--quiet] [--debug] <input.c>
```

The command line, the JSON pipeline format and the generated files are pesto's
stable interface: see [doc/stability.md](doc/stability.md). Changes are listed in
[CHANGELOG.md](CHANGELOG.md).

This tool allows to easily apply polyhedral transformation on C code.

It is divided in two parts : the command-line interface, and the library.

## Install

Pesto is built from source; there is no system package. Pick one of the options below
(details in [Build](#build)):

```bash
# 1. From source: install the dependencies listed below, then
git clone <repository-url> pesto && cd pesto
cmake -B build -DCMAKE_BUILD_TYPE=Release -DPESTO_ENABLE_BENCHMARKS=OFF -DPESTO_ENABLE_BENCH_REGRESSIONS=OFF
cmake --build build -j
cmake --install build --prefix ~/.local     # installs ~/.local/bin/pesto

# 2. Docker release image (pesto is on PATH, no sources inside)
docker run --rm -it -v "$PWD:/home/pesto/work" registry.gitlab.inria.fr/crossett/pesto:latest bash

# 3. Nix: run straight from the git repository, nothing to clone
nix run git+https://gitlab.inria.fr/crossett/pesto -- --help
nix shell git+https://gitlab.inria.fr/crossett/pesto             # shell with pesto on PATH
nix profile install git+https://gitlab.inria.fr/crossett/pesto   # or install it
```

Nix caches the branch a `git+https://...?ref=<branch>` URL points to for an hour: add `--refresh`
to the `nix` command to pick up newer commits.

The first build downloads and compiles every polyhedral dependency, so it takes a while.
Check the install with `pesto --help`. At run time `pesto` needs `gcc` and `clang-format`
on `PATH` (see [Dependencies](#dependencies)). The offline source tarball of a release is
described in [doc/releasing.md](doc/releasing.md).

## Build

### Dependencies

CMake downloads the pinned sources of every polyhedral library pesto uses (isl, PolyLib, PipLib,
OpenScop, candl, clan, CLooG, Pluto, barvinok, trahrhe) and builds them as part of the pesto
build. The pins are in [cmake/deps.json](cmake/deps.json). The system needs:

- a C/C++ compiler with C23 and C++23 support (GCC 14, or Clang 18 or newer)
- CMake (3.28 or newer; 3.30+ configures faster and skips dependency submodules), git, pkg-config, make or ninja
- GMP, NTL, bison and flex
- optionally cddlib (barvinok uses it when found)
- Python 3 for the tests (plus `sympy` for TPZ tiling)
- at run time, `gcc` (preprocessing) and `clang-format` (formatting) by default

The same list as Debian-like package list:

```bash
sudo apt install cmake gcc g++ git make pkgconf libgmp-dev libntl-dev bison flex python3 python3-sympy clang-format
```

### Build on your own machine

The supported CMake options are the following:

- `PESTO_ENABLE_BENCH_REGRESSIONS` (default `ON`): run PolyBench and NPDP kernels as regression tests (fetches their pinned sources)
- `PESTO_BENCH_POLYCC`: `polycc` command for the benchmark probe's Pluto reference column (empty: disabled)
- `PESTO_BENCH_DATASET` (default `medium`): problem sizes of the benchmark regressions and probe (`small`, `medium`, `large`)
- `PESTO_ENABLE_BENCHMARKS` (default `ON`): fetch the pesto-bench performance repository

What is built and installed (the library, the command line, the tests, which polyhedral libraries,
system copies of them) is chosen with the options of [doc/cmake.md](doc/cmake.md#options).

```bash
cmake -B build
cmake --build build -j
# now you can call the cli with
./build/cli/pesto [args]
# optional: install under <prefix> the pesto command (bin/pesto), libpesto, the polyhedral
# libraries, their headers and CMake packages (see "Use pesto as a library")
cmake --install build --prefix <prefix>
```

### Build using Docker

To build the container run the following command from the repository root:

```bash
docker build . -t pesto:latest -f docker/debian.dockerfile
```

Extra CMake options go through `--build-arg PESTO_CMAKE_ARGS="..."` (for example
`-DCMAKE_BUILD_TYPE=Release -DPESTO_ENABLE_BENCHMARKS=OFF`, as the release image does).

Then you can start a shell session in this container with the current host dir mounted as `/mnt` like this:

```bash
docker run -it --rm -v "$(pwd):/mnt" -w /mnt pesto:latest bash
```

Then inside the container you can call pesto with

```bash
$PESTO --config <path to json config> <input.c> -o <output.c>
```

CI builds the same image with its test configuration (Debug + sanitizers), see
[docker/README.md](docker/README.md).

### Build using nix

```bash
# Enter dev shell
nix develop
# Build pesto
cmake -B build
cmake --build build -j
```

Or build and install the `pesto` command as a Nix package (no tests):

```bash
nix build              # ./result/bin/pesto
nix run . -- --help
nix profile install .  # or add the flake's packages.<system>.default to your configuration
```

The flake reads the same pins as CMake, from `cmake/deps.json`, including the Nix hash of each
source: bump a pin with `utilities/update_dep.sh <name> <rev>`, which also updates the hash
(see [Updating a dependency](doc/releasing.md#updating-a-dependency)).

## Use pesto as a library

Other CMake projects can use libpesto and the polyhedral libraries pesto builds (isl, OpenScop,
PipLib, candl, clan, CLooG, Pluto, PolyLib, barvinok, trahrhe), as `pesto::<name>` targets:

```cmake
include(FetchContent)
FetchContent_Declare(pesto GIT_REPOSITORY https://gitlab.inria.fr/crossett/pesto.git GIT_TAG v1.0.0)
FetchContent_MakeAvailable(pesto)
target_link_libraries(my_tool PRIVATE pesto::pesto)
```

or `find_package(pesto)` after `cmake --install`. The polyhedral libraries can also be used
alone, without libpesto and its requirements.

- [doc/cmake.md](doc/cmake.md): FetchContent, `find_package`, the options and the targets.
- [doc/polyhedral.md](doc/polyhedral.md): the polyhedral libraries, alone or from the system.
- [doc/architecture.md](doc/architecture.md): charts of the command line, the library and their classes.
- [doc/library.md](doc/library.md): the C++ API (stable within 1.x), embedding pesto, and writing a pass.
- [doc/conventions.md](doc/conventions.md): naming and file conventions of the code.
- [examples/](examples): complete projects, also built by the `consumer` tests.

## CLI interface

New to pesto? Follow the [getting-started tutorial](doc/tutorial.md): a kernel, a
pipeline, the generated code explained, and how to run it and check the result.

After building, the executable is `build/cli/pesto`. Transformations are selected
with a JSON pipeline. `test/workflow/default.json` runs Pluto, then generates C
through CLooG:

```bash
./build/cli/pesto --config test/workflow/default.json test/workflow/kernel.c -o /tmp/kernel.pesto.c
gcc -O2 -fopenmp test/workflow/kernel.c -o /tmp/kernel.baseline -lm
gcc -O2 -fopenmp /tmp/kernel.pesto.c -o /tmp/kernel.transformed -lm
/tmp/kernel.baseline > /tmp/kernel.expected
OMP_NUM_THREADS=2 /tmp/kernel.transformed > /tmp/kernel.actual
cmp /tmp/kernel.expected /tmp/kernel.actual
```

With no configuration file, pesto applies no transformation: it only regenerates
the SCoP through CLooG, which is useful to check code generation alone:

```bash
./build/cli/pesto test/workflow/kernel.c -o /tmp/kernel.pesto.c
```

This source-to-source workflow accepts one `#pragma scop` / `#pragma endscop`
region per C input file. Input and output must be different files, and the output
directory must already exist. Generated iterators have their own block scope.
Intermediate code is isolated per invocation and removed when the bundle is
destroyed; the final source is published only after it has been written successfully.
Failures return a nonzero exit status. `--readscop` remains available for analysis
and dump pipelines; assembling a complete C source requires the original C input.

### JSON configuration

You can pass a json config file to the CLI interface.

```bash
pesto --config opt.json 2mm.c -o 2mm.pesto.c
```

### opt.json

```json
{
    "passes": [
        { "uuid": "pluto" },
        { "uuid": "codegen-cloog" }
    ]
}
```

More examples (algebraic, hybrid and trapezoidal tiling, skewing) are in
[utilities/configuration_examples/](utilities/configuration_examples/), and the
options of each pass in [doc/passes/](doc/passes/).

## Test

How to run each test suite (unit, workflow, fixtures, benchmarks, probe) is in
[doc/testing.md](doc/testing.md#running-the-tests).

Run the fast workflow regressions (builds the CLI and unit tests first):

```bash
cmake -S . -B build
cmake --build build --target check-workflow -j4
```

These checks exercise default and JSON pipelines, skew pass integration, generated
code compilation and full output comparison at sizes 1, 7, and 24 with one and two
threads, concurrent invocations, and error handling. Once built, they can also run
from the build root with `ctest --test-dir build --output-on-failure -L workflow`.

The compiler regression suite extends these smoke checks with small, deterministic
kernels, rather than performance benchmarks:

```bash
cmake --build build --target check-regressions -j4
```

It checks empty and tiny domains, negative and shifted bounds, triangular domains,
scalar temporaries, reductions with initialization and finalization, guarded loops,
multiple statements and nests, and a time-dependent stencil. The matrix covers
the default pipeline, Pluto tiles of size 3 and 64, hybrid tiling, and
algebraic tiling. Parameter tiling is checked with unit,
uneven `(3,5,7)`, and oversized `(64,65,66)` dividers. Every generated program is
compared against the original at sizes `0,1,2,3,4,7,8,9,17`, with two fixed input
patterns and `1,2,4` OpenMP threads. Full result dumps include untouched borders;
the fixtures use bounded integer arithmetic so equality is exact.

Baseline and generated C are compiled with AddressSanitizer and
UndefinedBehaviorSanitizer by default. Unsupported toolchains can explicitly use
`-DPESTO_REGRESSION_SANITIZERS=OFF`. To instrument PESTO itself as well, enable:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DPESTO_ENABLE_SANITIZERS=ON
cmake --build build --target check-regressions -j4
```

This adds ASan/UBSan to PESTO's own C/C++ targets, keeps assertions enabled, and
enables libstdc++ assertions without changing its ABI. External libraries retain
their own build flags. LeakSanitizer is disabled: this suite checks memory-access
safety and undefined behavior, rather than leaks in the dependency stack.
Restore the ordinary build with
`-DPESTO_ENABLE_SANITIZERS=OFF`.

The synthetic suite has about 50 CTest entries including the workflow tests and usually
takes tens of seconds after building. The target uses a CTest processor budget of 8;
individual matrix tests reserve 4 for their OpenMP runs. To replay a failure:

```bash
ctest --test-dir build --output-on-failure -R '^regression-triangle-algebraic$'
```

Inputs, generated code and headers, configurations, command logs, diagnostics,
and result dumps remain in `build/test/regression/cases/<test-name>/`. Set
`PESTO_REGRESSION_ARTIFACT_DIR` to change that directory. The CI job retains these
artifacts when a test fails. No random sampling or timing thresholds are used.

The strided-loop fixture goes directly through CLooG; Pluto's importer cannot
handle its local dimensions and has a separate diagnostic regression. Nonpositive
tile sizes and multiple SCoP regions must also fail cleanly.

### Benchmark regressions (PolyBench and NPDP)

Details and the known issues are in [doc/testing.md](doc/testing.md).

`check-regressions` also runs real kernels: [PolyBench/C 4.2.1](https://sourceforge.net/projects/polybench/)
(official tarball, SHA256-pinned) and [NPDP Bench](https://github.com/Zetsyog/NPDP_Bench)
(pinned commit), both fetched at configure time. Each allowlisted (kernel, pipeline)
pair is a CTest case labelled `bench` (`ctest --test-dir build -L bench`). The
original and the transformed kernel are compiled with the same flags (ASan/UBSan,
`-ffp-contract=off`), and their result dumps must be identical:

- PolyBench at the `PESTO_BENCH_DATASET` dataset (default `MEDIUM`), NPDP at `N = 200`, `500` or `1000` (small, medium, large) with two seeds;
- three tile divider sets (TPZ: `DIV0 >= 2`, `DIV2 >= 4`, as in the performance runs);
- `1, 2, 4` OpenMP threads.

For trapezoidal tiling the harness generates `maxcut.h` with
`utilities/gen_maxcut.py` (needs Python 3, `sympy`, and barvinok's `iscc`, which
the build provides as `build/bin/iscc`), from the command emitted in the generated source, with the
parameters bound to the instance being run. With the TpzTiling option `"maxcut": "trahrhe"`
(see [doc/passes/TpzTilingPass.md](doc/passes/TpzTilingPass.md)), pesto writes the header itself
and the script is not needed.

Pipelines live in `test/regression/pipelines/`; `handtuned` is the hand-tuned
configuration in `test/regression/pipelines/handtuned/{polybench,npdp}/<kernel>.json`.
The pipelines tested for each kernel, and why others are left out, are in
`test/regression/benchmarks.txt`.

The allowlist in `test/regression/benchmarks.txt` holds the pairs that pass,
with the reason for every excluded pair. To review it, run the probe: every
kernel through every pipeline, in a separate CTest directory that a
plain `ctest` never runs:

```bash
cmake --build build --target check-bench-probe
# report: build/bench-probe/probe-report.md (and .csv)
```

The report lists passing pairs that are not allowlisted yet, and fails if an
allowlisted pair fails. CI runs it on scheduled pipelines. A Pluto reference
column helps tell pesto bugs from kernels the toolchain cannot handle:

```bash
docker build -t pesto-pluto-ref:0.13.0 -f docker/pluto.dockerfile docker
cmake -B build -DPESTO_BENCH_POLYCC=$PWD/test/regression/polycc-docker.sh
```

## Build for development

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DPESTO_BENCH_POLYCC=$PWD/test/regression/polycc-docker.sh
cmake --build build -j
```

```nushell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DPESTO_BENCH_POLYCC=($env.PWD | path join test regression polycc-docker.sh)
cmake --build build -j
```

## Contributing and releases

- What 1.x keeps stable: [doc/stability.md](doc/stability.md). Changes: [CHANGELOG.md](CHANGELOG.md).

- Commit message conventions, template and hook: [doc/contributing.md](doc/contributing.md).
- Cutting a release, the release artifacts, and building the offline source tarball:
  [doc/releasing.md](doc/releasing.md).

## License

Pesto is under the [MIT license](LICENSE). The `pesto` executable statically links
GPL and LGPL libraries (barvinok, CLooG, candl, ...), which matters when you
redistribute binaries: a `pesto` binary (such as the release Docker image) is a
combined work under the GPL v3 or later, see [THIRD_PARTY.md](THIRD_PARTY.md).
