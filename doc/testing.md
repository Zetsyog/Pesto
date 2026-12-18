<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/pesto-logo/pesto-banner-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/pesto-logo/pesto-banner-light.svg">
  <img alt="pesto" src="assets/pesto-logo/pesto-banner-light.svg" width="160">
</picture>

# Testing

Pesto's correctness tests are differential: a program and its transformed version
are compiled with the same flags, run on the same inputs, and their full result
dumps must be byte-identical. Everything runs through CTest: CMake registers the
cases, and each case runs a Python script from `test/harness/` (Python >= 3.10,
standard library only; `gen_maxcut.py` additionally needs `sympy`).

| Suite | CTest label | Content | Typical time |
| --- | --- | --- | --- |
| [Unit tests](#unit-tests) | `workflow` | GTest, `test/GTest/` | < 1 s |
| [Workflow](#workflow) | `workflow` | CLI behaviour: default and JSON pipelines, errors, concurrent runs | seconds |
| [Fixture regressions](#fixture-regressions) | `regression` | small synthetic kernels, `test/regression/fixtures/` | under a minute |
| [Benchmark regressions](#benchmark-regression-cases) | `regression;bench` | the tested PolyBench/NPDP (kernel, pipeline) pairs of `benchmarks.txt` | minutes |
| [Benchmark probe](#benchmark-probe) | (own directory) | every PolyBench/NPDP kernel through every pipeline | longer than the regressions; scales with the dataset |
| [Consumer tests](#consumer-tests) | `consumer` | the `examples/` projects: pesto used from other CMake projects | minutes (each builds pesto again) |

`check-regressions` runs the unit, workflow, fixture, and benchmark suites; it is
the CI merge gate. CI builds pesto once, inside the Docker image (Debug + sanitizers),
and the test jobs run ctest on that build. The probe is a report, not a gate: it runs on
scheduled pipelines, and on demand in manual ones.

## Datasets in CI

| Pipeline | Regressions | Probe |
| --- | --- | --- |
| Merge request to `main` | `medium` | not run |
| Manual (`web`) | `medium`, selectable | `medium`, started by hand |
| Scheduled | `medium`, selectable | `medium` |
| Release tag | `medium` | not run |

The `PESTO_BENCH_DATASET` CI variable selects the dataset of the regressions; set it in
the "Run pipeline" form or on a schedule to override the default.

The weekly run is a pipeline schedule, which GitLab does not read from
`.gitlab-ci.yml`: create it under **Build > Pipeline schedules** (for example cron
`0 2 * * 6`, Saturday 02:00), on a branch whose `.gitlab-ci.yml` has these rules.
The `large` dataset is not run by default: its regressions take more than 3 h on the
4-core CI runners, over the job's 1 h 30 timeout. Run it locally, or raise the
`timeout` of `test:compiler-regressions` on a branch first.

## Running the tests

Configure once:

```bash
cmake -S . -B build
```

The `test/` directory is excluded from the default build, so a plain
`cmake --build build` does not build the unit-test binary. Use the `check-*`
targets below, which build what they need first. Running `ctest` directly
without them reports the GTest cases as "Not Run". Build them with
`cmake --build build --target pesto_gtest` first.

All `ctest` commands below can also run from inside `build/` without
`--test-dir build`. Add `--output-on-failure` to see why a case failed, and
`--parallel <n>` (or `-j<n>`) to run cases concurrently.

### Everything (CI gate)

```bash
cmake --build build --target check-regressions -j8
```

This runs every case labelled `workflow` or `regression` (unit, workflow, fixture,
and benchmark suites) with `--parallel 8`. It does not run the probe.

### Unit tests

```bash
cmake --build build --target unit-tests          # builds and runs pesto_gtest directly
ctest --test-dir build -L workflow -E '^workflow-'   # the same tests, through CTest
```

The GTest cases are named `<Suite>.<Test>`, for example
`ParamConstraint.IslExpression`. To run one:

```bash
ctest --test-dir build --output-on-failure -R '^ParamConstraint\.IslExpression$'
```

### Workflow

```bash
cmake --build build --target check-workflow      # also runs the unit tests (same label)
ctest --test-dir build --output-on-failure -R '^workflow-'   # workflow cases only
```

The cases are `workflow-default`, `-json`, `-skew`, `-errors`, and `-concurrent`.

### Fixture regressions

```bash
ctest --test-dir build --output-on-failure -L regression -LE bench --parallel 8
```

Cases are named `regression-<fixture>-<pipeline>[-<tile>]`, for example
`regression-triangle-algebraic`, plus `regression-rejections` (inputs pesto must
reject). To run one fixture:

```bash
ctest --test-dir build --output-on-failure -R '^regression-triangle-'
```

Artifacts are kept in `build/test/regression/cases/<test-name>/`.

### Benchmark regression cases

```bash
ctest --test-dir build --output-on-failure -L bench --parallel 8
```

Cases are named `bench-<suite>-<kernel>-<pipeline>`. Select them with a regex:

```bash
ctest --test-dir build --output-on-failure -R '^bench-polybench-gemm-algebraic$'  # one case
ctest --test-dir build --output-on-failure -R '^bench-polybench-3mm-'             # one kernel
ctest --test-dir build --output-on-failure -L bench -R 'tpz$'                     # one pipeline
ctest --test-dir build --output-on-failure -R '^bench-npdp-'                      # one suite
```

Artifacts are kept in `build/test/regression/cases/<test-name>/`. The sources are
fetched at configure time (see [Sources](#sources)). `pluto` cases exist only when
`PESTO_BENCH_POLYCC` is set (see [Pluto reference](#pluto-reference)).

### Benchmark probe

```bash
cmake --build build --target check-bench-probe
```

See [The probe](#the-probe) for the report it writes and how to rerun a subset.

### Consumer tests

```bash
ctest --test-dir build --output-on-failure -L consumer --parallel 4
```

Each project of [examples/](../examples) is configured, built and run in
`build/test/consumer/<name>/`, against this source tree, the way another project
uses pesto ([cmake.md](cmake.md)):

| Case | Checks |
| --- | --- |
| `consumer-fetchcontent` | FetchContent: pesto builds as a subproject, without its CLI, and leaves the parent's `BUILD_SHARED_LIBS` alone |
| `consumer-polyhedral-only` | `SOURCE_SUBDIR polyhedral` builds only isl, OpenScop and PolyLib |
| `consumer-custom-pass` | a pass written outside pesto, in a shared library (the static libraries are position independent) |
| `consumer-install`, `consumer-find_package` | `cmake --install` of this build, then `find_package(pesto)` on it |

They reuse the sources this build fetched (`FETCHCONTENT_SOURCE_DIR_<NAME>`), so
they need no network, but each FetchContent case builds pesto and the polyhedral
libraries again. `consumer-find_package` needs a complete build of pesto (`cmake
--build build`). They are not part of `check-regressions`: CI runs them in their
own job, `test:consumer`.

### Options that change what runs

| CMake option | Effect |
| --- | --- |
| `-DPESTO_REGRESSION_SANITIZERS=OFF` | compile baseline and generated C without ASan/UBSan |
| `-DPESTO_ENABLE_BENCH_REGRESSIONS=OFF` | drop the benchmark regressions and the probe |
| `-DPESTO_BENCH_POLYCC=<polycc command>` | add the `pluto` reference pipeline |
| `-DPESTO_BENCH_DATASET=small\|medium\|large` | problem sizes of the benchmark regressions and the probe (default `medium`; see [Datasets in CI](#datasets-in-ci)) |
| `-DPESTO_REGRESSION_ARTIFACT_DIR=<dir>` | where fixture and benchmark cases keep their artifacts |
| `-DPESTO_ENABLE_SANITIZERS=ON` | instrument pesto itself with ASan/UBSan (use with `CMAKE_BUILD_TYPE=Debug`; the sanitizer runtimes are linked statically) |

### Replaying a failure by hand

`ctest --test-dir build -V -R '^<name>$'` prints the exact harness command of a
case. Each work directory holds `commands.log` (every command the case ran),
`<phase>.out` and `<phase>.err`, and `result.txt` (the classified outcome, see
[The harness](#the-harness)).

## Layout

```text
test/harness/          what a case does at run time (Python)
  harness.py           shared helpers: run a phase, classify failures, hash dumps
  run_fixture.py       one fixture through one pipeline
  run_bench.py         one PolyBench/NPDP kernel through one pipeline
  reject.py            inputs pesto must reject
  workflow.py          CLI behaviour (workflow suite)
  probe_report.py      runs the probe and writes the report
test/regression/       which cases exist (CMake)
  CMakeLists.txt       fixture x pipeline matrix, rejections
  benchmarks.txt       the benchmark table: every kernel and its tested pipelines
  benchmarks.cmake     source fetches, probed pipelines, ctest cases and probe from the table
  pipelines/*.json.in  pesto configurations (@TILE@: fixed Pluto tile size)
  pipelines/handtuned/ hand-tuned per-kernel configurations, <suite>/<kernel>.json
  polycc-docker.sh     polycc from docker/pluto.dockerfile (Pluto reference)
  fixtures/            synthetic kernels for run_fixture.py
test/consumer/         the examples/ projects as consumer tests
  CMakeLists.txt       the cases and what each one checks
  run_example.cmake    configure, build and run one example
```

Every script takes its inputs as command-line options (`--help` lists them);
`ctest -V -R <name>` prints the exact command line of a case.

## The harness

Each case owns a work directory. Every command is appended to `commands.log`, and
its output is kept as `<phase>.out` / `<phase>.err`, so a failure can be replayed
by hand. The first failure is classified and written to `result.txt`:

| Status | Meaning |
| --- | --- |
| `transform-fail` | pesto (or polycc) failed, or produced no output |
| `maxcut-fail` | `maxcut.h` generation failed (trapezoidal tiling) |
| `baseline-fail` | the original program did not build or run (harness or source problem) |
| `compile-fail` | the generated code does not compile |
| `crash` | the transformed program exited with an error |
| `sanitizer` | ASan/UBSan report |
| `timeout` | a phase exceeded its limit, or CTest killed the case |
| `mismatch` | the result dump differs from the original's |
| `pass` / `pass-untiled` | identical results; `pass-untiled` means a parameter-tiling pipeline produced no `DIV` macro |
| `harness-error` | the test script itself raised an exception (a harness bug, traceback in the CTest output) |

Each command runs in its own process group; on timeout the whole group is
killed, including processes forked by pesto.
Phases have a 60 s limit (300 s for compiling transformed code, as `maxcut.h` can
reach megabytes).

Code is compiled with `-O2 -fopenmp -ffp-contract=off` plus
`-fsanitize=address,undefined` (disable with `-DPESTO_REGRESSION_SANITIZERS=OFF`).
`-ffp-contract=off` matters: without it, FMA contraction differs between the
original and the transformed loops and floating-point results diverge.

## Benchmark regressions

### Sources

Both suites are fetched at configure time by `benchmarks.cmake`:

- PolyBench/C 4.2.1-beta, the official tarball, pinned by SHA256;
- [NPDP Bench](https://github.com/Zetsyog/NPDP_Bench), pinned commit. Its kernels
  take the size as a parameter `n` of `kernel_<name>(int n, ...)`, so `N` never
  appears in a scop.

With `FETCHCONTENT_FULLY_DISCONNECTED=ON` on a fresh build directory, the sources
are missing: CMake warns and disables the suite. Configure once with
`-DFETCHCONTENT_FULLY_DISCONNECTED=OFF`. `-DPESTO_ENABLE_BENCH_REGRESSIONS=OFF`
disables it.

### What a case checks

| | PolyBench | NPDP |
| --- | --- | --- |
| Instances (`PESTO_BENCH_DATASET`) | `SMALL_DATASET`, `MEDIUM_DATASET` or `LARGE_DATASET` | `N = 200`, `500` or `1000` x `NPDP_RSEED = 1, 7` |
| Dump | `-DPOLYBENCH_DUMP_ARRAYS` (stderr) | `-DNPDP_DUMP` (stderr) |
| Extra sources | `utilities/polybench.c` | headers in `include/` |

For each instance, the transformed program is built with several tile divider
sets and run with 1, 2, and 4 OpenMP threads. Parameter tiling (`algebraic`,
`hybrid`, `tpz`) leaves tile sizes symbolic: pesto never sees them, the generated
code reads them from the `DIVn` macros, set here with `-DDIVn=...` at compile
time. Only `pluto-like` has fixed tile sizes, through `@TILE@`.

| Generated code | Divider sets |
| --- | --- |
| No `DIV` macros | none |
| Parameter tiling | uneven `(3,5,7,11)`, oversized `(31,33,35,37)` for `DIV0..DIV3` |
| Trapezoidal tiling | `(DIV0, DIV2)` = `(2,4)`, `(3,5)`, `(64,67)`; `DIV1` keeps its default |

The trapezoidal ranges follow the pesto-bench performance runs (`DIV0 >= 2`,
`DIV2 >= 4`); smaller values are outside what TpzTiling supports.

With large dividers, a slice can be thinner than one column of the level it
cuts. Both of its ends then land on the same column, giving `lb == ub + 1`: the
slice is empty, and the next one starts at that column, so the partition stays
exact. The generated bound check (`boundCorrectionStrategy`) accepts this and only
fires on `lb > ub + 1`, which means the bounds are wrong.

The non-fatal TpzTiling warning `Warning: target volume too small.` (two lines on
stderr) is removed from dumps before comparison.

### Trapezoidal tiling and `maxcut.h`

With the TpzTiling option `"maxcut": "trahrhe"`, pesto writes
`generated.maxcut.h` itself and the harness has nothing to generate: the steps
below only apply to the default `"maxcut": "script"`.

TpzTiling output includes `maxcut.h` and documents, in a comment, the
`gen_maxcut.py` command that produces it. For each instance and `DIV0`, the
harness:

1. reads the domain, `--t` (`DIV0` times the band stride) and `--f1` from that
   comment;
2. resolves the domain parameters for the instance: PolyBench `_PB_X` is the
   dataset macro `X` (printed by a small helper program); NPDP `n` is `N` and `l`
   is 0 (`NPDP_MIN_LOOP`);
3. instantiates the domain: substitutes the values for the parameters
   (`4_PB_TSTEPS` becomes `4*100`) and empties the parameter list (`[] -> { ... }`).
   The constraints left without variables (pesto's parameter context, such as
   `_PB_N >= 0`) are checked, then dropped: an instance outside that context is
   a `maxcut-fail`. A concrete domain also keeps `lexmin(x1)` from being
   piecewise in a parameter;
4. runs `utilities/gen_maxcut.py` (Python 3, `sympy`, barvinok's `iscc` from the
   build) with `--func max_cut_volume`. Without parameters it emits
   `max_cut_volume(long b)`, the function the generated code calls.

`maxcut.h` is regenerated for every `DIV0` (one `maxcut-<instance>-t<t>` phase
each), since `--t` depends on it.

### Pipelines

| Pipeline | Configuration |
| --- | --- |
| `default` | no `--config`: CLooG regenerates the input, without Pluto |
| `pluto-like` | Pluto tiling (tile size 7 for benchmarks) + CLooG |
| `algebraic` | Pluto + algebraic parameter tiling |
| `hybrid` | Pluto + algebraic/rectangular parameter tiling |
| `tpz` | Pluto diamond tiling + TpzTiling |
| `handtuned` | the hand-tuned configuration `test/regression/pipelines/handtuned/<suite>/<kernel>.json` |
| `pluto` | Pluto's `polycc --tile --parallel --nounroll` (reference, probe only) |

The probe runs every kernel through `default`, `pluto-like`, `algebraic`, `hybrid`
and `tpz` (`PESTO_BENCH_PIPELINES` in `benchmarks.cmake`), plus `handtuned` when the
kernel has a hand-tuned configuration and `pluto` when `PESTO_BENCH_POLYCC` is set.
Many of these pairs are expected to fail (trapezoidal kernels are not valid with
algebraic tiling; NPDP kernels need the skew of their hand-tuned configuration
before trapezoidal tiling): the probe exists to notice when one starts passing.

Per-kernel `polycc` flags go in `PESTO_BENCH_POLYCC_FLAGS_<kernel>` (heat-3d uses
`--nocloogbacktrack`).

### Tested pairs (allowlist)

`test/regression/benchmarks.txt` has one row per kernel; its last columns are the
pipelines tested by CTest:

```text
# suite    kernel                              tested pipelines
polybench  linear-algebra/blas/gemm            default pluto-like algebraic hybrid
polybench  linear-algebra/kernels/bicg         pluto-like algebraic hybrid  # default: ...
```

The first row creates `bench-polybench-gemm-default`, `bench-polybench-gemm-pluto-like`,
and so on. A likely pipeline left out of a row has its reason in the trailing
comment; `-` means no tested pipeline. Configuring fails with a clear message on a
malformed row, an unknown suite, or a tested pipeline the probe does not run for
that kernel. Editing the file re-runs CMake on the next build. Replay one case with:

```bash
ctest --test-dir build --output-on-failure -R '^bench-polybench-gemm-algebraic$'
# artifacts: build/test/regression/cases/bench-polybench-gemm-algebraic/
```

## The probe

```bash
cmake --build build --target check-bench-probe
```

runs every kernel through every pipeline, in parallel, from `build/bench-probe/` — a separate
CTest directory, so a plain `ctest` never runs it. It writes:

- `build/bench-probe/probe-report.md`: a kernel x pipeline table of statuses,
  allowlisted cells in bold, then the passing pairs that are not allowlisted yet,
  and the allowlisted pairs that fail;
- `build/bench-probe/probe-report.csv`;
- `build/bench-probe/cases/<suite>/<kernel>/<pipeline>/`: each case's artifacts.

The latest report is kept in [probe-report.md](probe-report.md) (and
[probe-report.csv](probe-report.csv)); copy the new one there after a full probe,
with its provenance line (date, commit, dataset, build type, phase limit).

The target fails when an allowlisted pair fails. To rerun a subset, then refresh
the report without running everything:

```bash
ctest --test-dir build/bench-probe -R 'seidel-2d' --parallel 4
python3 test/harness/probe_report.py --probe-dir build/bench-probe --report-only
```

### Pluto reference

The `pluto` column runs the same checks on Pluto's own output, to tell pesto bugs
from kernels the polyhedral toolchain cannot handle. Pesto builds libpluto
without `polycc`, so the probe uses the image from `docker/pluto.dockerfile`:

```bash
docker build -t pesto-pluto-ref:0.13.0 -f docker/pluto.dockerfile docker
cmake -B build -DPESTO_BENCH_POLYCC=$PWD/test/regression/polycc-docker.sh
```

`polycc-docker.sh` mounts the current directory at the same path and assumes
rootless Docker (files written by the container then belong to the caller).
`PESTO_PLUTO_IMAGE` selects another image.

## Adding things

- **A fixture**: add `test/regression/fixtures/<name>.c` (see `fixture.h`: `argv[1]` is the size,
  `argv[2]` the seed, results on stdout) and a `pesto_regression()` line in
  `test/regression/CMakeLists.txt`: `pesto_regression(<fixture> <pipeline>
  [TILE <size>])`, where `TILE` only applies to pipelines with `@TILE@`.
  Fixtures run parameter-tiled code with unit `(1,1,1)`, uneven `(3,5,7)`, and
  oversized `(64,65,66)` `DIV0..DIV2`.
- **A benchmark kernel**: add a row to `test/regression/benchmarks.txt`.
- **A pipeline**: add `pipelines/<name>.json.in`, then list it in the
  `PESTO_BENCH_CLASS_PIPELINES_*` variables of `benchmarks.cmake`.
- **A hand-tuned configuration**: add
  `pipelines/handtuned/{polybench,npdp}/<kernel>.json`; the probe picks it up as
  the `handtuned` pipeline for trapezoidal kernels.
- **A tested pair**: run the probe, then add the pipeline to the kernel's row in
  `benchmarks.txt` and drop it from the row's comment.

## Known issues (probe of 2026-12-18)

178 of 267 probe cases pass ([probe-report.md](probe-report.md): commit `62c9adb`,
medium dataset, Debug build, 300 s limit per phase, with the `pluto` column), and
every allowlisted pair passes. The large dataset was not rerun for this probe.

Pesto (every failure is a clean error with exit 1; no case crashes):

- Algebraic and hybrid tiling gave **wrong results** on NPDP counting_im and
  zuker, with one thread and every tile size. Param-tiling now rejects both, and
  PolyBench nussinov, with `transform-fail` (see [ParamTilingPass.md](passes/ParamTilingPass.md#statements-the-tile-bounds-do-not-cover)).
  The causes were not in trahrhe's tile bounds:
  - zuker: the tile bounds of a statement group are computed from the domain of
    its deepest statement only (the `k`-`m` loops), and the first tile starts
    where that statement has work. The other statements also run at
    `j <= i + 3`; those iterations were skipped. PolyBench nussinov has the same
    shape (its `k` loop is empty at `j = i + 1`) and lost 9 of 1770 iterations
    at N = 60: it passed the probe only because PolyBench's data makes those
    updates no-ops. It is rejected as well (`transform-fail` in this probe).
  - counting_im: Pluto tiles the statement after the `k` loop on `j / 32` and
    places it with the guard `t1 <= 32 * t3 + 31` on its tile loop `t3`.
    param-tiling replaced `t3` with parametric tiles and kept the guard, so the
    statement ran several times or not at all.
- Parameter tiling rejects skewed tiles (`skewed-tiles`: "the tile loops are
  skewed"); the experimental run-time scheduled tiling stays opt-in. This ends
  algebraic and hybrid on PolyBench cholesky, fdtd-2d, floyd-warshall, heat-3d,
  jacobi-1d, jacobi-2d, lu, seidel-2d, trisolv, and NPDP mcm, mea, nw, sw, sw3d,
  triang. On lu and cholesky this replaces wrong results, on fdtd-2d, heat-3d,
  sw3d, and floyd-warshall transforms or cases that ran past their limits, and on
  jacobi-1d, jacobi-2d, and seidel-2d passes that went through skewed tiles.
  With scheduled tiling enabled, skewed tiles over a single tiled loop are still
  rejected (trisolv, mcm, nw, sw, triang; checked before this probe, which runs
  the default configuration only).
- TpzTiling rejects every kernel but the stencils, symm, lu, and cholesky
  ("Trapezoidal tiling cannot be performed on this scop"), as expected: several
  top-level loops (2mm, bicg, gemm, gesummv, syrk, syr2k), or dependences
  outside the `(1,0)`-`(1,1)` cone (mvt, nussinov, trisolv, ...). trisolv and
  the NPDP kernels need the skew of their hand-tuned configuration first.
- NPDP mcc (algebraic, hybrid): param-tiling rejects it, as for counting_im (a
  statement guard uses the tile loop iterator `t3`); it used to exceed 300 s in
  the "Applying tiling" step. trahrhe v7.0.0 fixed the earlier crash (`add_union` in `legacy/math.c`
  split `exists (e0 : ...)` constraints at the `:`).
- symm, ludcmp, and durbin end `pass-untiled` with algebraic and hybrid tiling:
  parameter tiling finds nothing to tile.

Configurations and sources:

- PolyBench adi: clan cannot parse `(DATA_TYPE)_PB_N` (line 81), so every
  pipeline fails, `pluto` included.
- NPDP sw3d: the sequential baseline takes more than 300 s at size 500, so
  `default` and `pluto-like` time out; `polycc` also exceeds 300 s.

Toolchain:

- Pluto's own output gives wrong results with 2 threads on nussinov (PolyBench
  and NPDP) and NPDP zuker.

Passing but not tested yet (candidates for `benchmarks.txt`):

- NPDP counting, knuth, and nussinov: `algebraic`, `hybrid`.
- NPDP mea and zuker: `default`, `pluto-like`.
- PolyBench durbin, floyd-warshall, and ludcmp: `default`, `pluto-like`.

Solved since the 2026-11-30 probe:

- The lu and cholesky wrong results and the fdtd-2d, heat-3d, sw3d, and
  floyd-warshall timeouts under algebraic and hybrid tiling: now clean
  skewed-tile rejections (see above), not fixes of the tile bounds.
- NPDP mcc no longer crashes trahrhe (v7.0.0).
- PolyBench trisolv (`tpz`) no longer aborts: it is a clean rejection.
- PolyBench trisolv (`handtuned`) passes and is tested. The skew pass now
  gives the statements around the `j` loop a value of `j` (`substitute`, or
  inferred with a warning) and moves them into that loop; TpzTiling guards
  every statement outside the point loop on its point coordinate, not only a
  trailing group (a leading one was detached with the point loop, which left
  the tiles empty).
- NPDP mea passes `default` and `pluto-like` on the medium dataset; its baseline
  timed out only at size 1000.

Earlier fixes worth remembering:

- PolyBench durbin (`pluto-like`, `algebraic`, `hybrid`) gave wrong results with
  2 threads. When Pluto found no parallel loop, pesto's fallback analysis took
  the statement-ordering scattering dimension for a dependence-free loop. A
  dimension now counts as a loop only if some statement iterates over it.
- PolyBench cholesky (`tpz`, `handtuned`) gave wrong results with one thread,
  from three TpzTiling bugs. The inner domain dropped the `t2 = 0` column and
  the first and last gap values (the reduction extent `0 <= t3 < t2` was
  intersected into the outer dims, and the diagonal sqrt was left out). The z
  tile went above the gap although the point body had statements beside the
  reduction, which then ran once per z tile. And the sqrt ran after both fronts
  of a slice, after reads of it in the same slice; it now runs inside the front,
  guarded on its scattered point coordinate. The reduction extent is the
  `reductionExtent` option of TpzTiling: the default `auto` uses the wide extent
  on cholesky, lu, mcc, and PolyBench nussinov, where `tight` (the previous
  behaviour) may balance slices better.
- NPDP triang (`handtuned`): the scop had two top-level loops, and TpzTiling
  tiles only one. The kernel (NPDP_Bench `f9c9f60`) now keeps every scop
  statement on the same `gap` range, and TpzTiling rejects scops with several
  top-level loops instead of emitting the others untiled with stale tile bounds.
- Wrong results on jacobi-2d (`tpz`) with oversized tiles and 2 threads: fixed
  by centering the TpzTiling cut on its real height in the slice.
