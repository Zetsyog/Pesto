# Benchmark probe

Probe of 2026-12-02: commit `ac94374`, medium dataset, Debug build, 300 s per phase, `pluto` column via `polycc-docker.sh`.

179/267 cases pass. Bold cells are tested pipelines of test/regression/benchmarks.txt; `-` means the pipeline does not apply. Details: `cases/<suite>/<kernel>/<pipeline>/`.

| kernel | default | pluto-like | algebraic | hybrid | tpz | handtuned | pluto |
|---|---|---|---|---|---|---|---|
| npdp/counting | **pass** | **pass** | pass | pass | transform-fail | **pass** | **pass** |
| npdp/counting_im | **pass** | **pass** | mismatch | mismatch | transform-fail | **pass** | **pass** |
| npdp/knuth | **pass** | **pass** | pass | pass | transform-fail | **pass** | **pass** |
| npdp/mcc | **pass** | **pass** | timeout | timeout | transform-fail | **pass** | **pass** |
| npdp/mcm | **pass** | **pass** | transform-fail | transform-fail | transform-fail | **pass** | **pass** |
| npdp/mea | pass | pass | transform-fail | transform-fail | transform-fail | - | pass |
| npdp/nussinov | **pass** | **pass** | pass | pass | transform-fail | **pass** | mismatch |
| npdp/nw | **pass** | **pass** | transform-fail | transform-fail | transform-fail | **pass** | **pass** |
| npdp/sw | **pass** | **pass** | transform-fail | transform-fail | transform-fail | **pass** | **pass** |
| npdp/sw3d | timeout | timeout | transform-fail | transform-fail | transform-fail | - | timeout |
| npdp/triang | **pass** | **pass** | transform-fail | transform-fail | transform-fail | **pass** | **pass** |
| npdp/zuker | pass | pass | mismatch | mismatch | transform-fail | - | mismatch |
| polybench/2mm | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/3mm | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/adi | transform-fail | transform-fail | transform-fail | transform-fail | transform-fail | - | transform-fail |
| polybench/atax | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/bicg | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/cholesky | **pass** | **pass** | transform-fail | transform-fail | **pass** | **pass** | **pass** |
| polybench/correlation | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/covariance | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/deriche | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/doitgen | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/durbin | pass | pass | pass-untiled | pass-untiled | transform-fail | - | pass |
| polybench/fdtd-2d | **pass** | **pass** | transform-fail | transform-fail | **pass** | - | **pass** |
| polybench/floyd-warshall | pass | pass | transform-fail | transform-fail | transform-fail | - | pass |
| polybench/gemm | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/gemver | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/gesummv | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/gramschmidt | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/heat-3d | **pass** | **pass** | transform-fail | transform-fail | **pass** | - | **pass** |
| polybench/jacobi-1d | **pass** | **pass** | transform-fail | transform-fail | **pass** | - | **pass** |
| polybench/jacobi-2d | **pass** | **pass** | transform-fail | transform-fail | **pass** | - | **pass** |
| polybench/lu | **pass** | **pass** | transform-fail | transform-fail | **pass** | **pass** | **pass** |
| polybench/ludcmp | pass | pass | pass-untiled | pass-untiled | transform-fail | - | pass |
| polybench/mvt | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/nussinov | **pass** | **pass** | pass | pass | transform-fail | **pass** | mismatch |
| polybench/seidel-2d | **pass** | **pass** | transform-fail | transform-fail | **pass** | **pass** | **pass** |
| polybench/symm | **pass** | **pass** | pass-untiled | pass-untiled | **pass** | **pass** | **pass** |
| polybench/syr2k | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/syrk | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |
| polybench/trisolv | **pass** | **pass** | transform-fail | transform-fail | transform-fail | transform-fail | **pass** |
| polybench/trmm | **pass** | **pass** | **pass** | **pass** | transform-fail | - | **pass** |

## Passing but not allowlisted

- npdp/counting/algebraic
- npdp/counting/hybrid
- npdp/knuth/algebraic
- npdp/knuth/hybrid
- npdp/mea/default
- npdp/mea/pluto-like
- npdp/nussinov/algebraic
- npdp/nussinov/hybrid
- npdp/zuker/default
- npdp/zuker/pluto-like
- polybench/durbin/default
- polybench/durbin/pluto-like
- polybench/floyd-warshall/default
- polybench/floyd-warshall/pluto-like
- polybench/ludcmp/default
- polybench/ludcmp/pluto-like
- polybench/nussinov/algebraic
- polybench/nussinov/hybrid

## Allowlisted but failing

None.
