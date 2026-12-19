<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/pesto-logo/pesto-banner-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/pesto-logo/pesto-banner-light.svg">
  <img alt="pesto" src="assets/pesto-logo/pesto-banner-light.svg" width="160">
</picture>

# Getting started

This tutorial takes a small C kernel, tiles and parallelizes it with pesto, and checks that
the generated program computes the same result. It needs a built `pesto` (see
[Install](../README.md#install)), `gcc` and `clang-format` on `PATH`. The commands run from
the root of the repository and use `build/cli/pesto`; replace it with `pesto` if you installed it.

The files of the tutorial are in [doc/tutorial/](tutorial):
[kernel.c](tutorial/kernel.c) and [pipeline.json](tutorial/pipeline.json).

## 1. The kernel

```c
#pragma scop
	for (i = 0; i < n; i++) {
		for (j = 0; j < n; j++) {
			for (k = 0; k < n; k++) {
				C[i][j] += A[i][k] * B[k][j];
			}
		}
	}
#pragma endscop
```

This is a matrix product. Pesto only transforms the code between `#pragma scop` and
`#pragma endscop` (one region per file); everything else is copied unchanged. Two things matter
for the tiling used below:

- the size is the run-time variable `n`, not a constant. Tiling is parametric: the tile
  sizes are chosen at compile time and the loop bounds depend on `n`;
- `main` prints every element of `C`, so a wrong result is detected by comparing outputs.

## 2. The pipeline

A pipeline is the list of passes to apply, in a JSON file (see [passes.md](passes.md)):

```json
{
    "passes": [
        {
            "uuid": "pluto",
            "options": { "tile": true, "parallel": true }
        },
        {
            "uuid": "param-tiling",
            "gen-trahrhe": true,
            "types": ["algebraic"]
        },
        { "uuid": "codegen-cloog" }
    ]
}
```

1. `pluto` computes a schedule and finds the parallel loop ([PlutoPass](passes/PlutoPass.md)).
   `"tile": true` makes it tile the loops. Without it, there is nothing for the next pass to do:
   `param-tiling` logs `No statement groups found, skipping tiling`.
2. `param-tiling` replaces the tile loops of Pluto by parametric ones
   ([ParamTilingPass](passes/ParamTilingPass.md)). With `"algebraic"` the tile bounds are computed
   so that every tile has the same number of iterations. `"gen-trahrhe": true` writes the header
   with the functions that compute these bounds: **the generated program does not compile without
   it**.
3. `codegen-cloog` prints the C code. It ends every pipeline.

## 3. Run pesto

```bash
mkdir -p /tmp/tutorial
build/cli/pesto --config doc/tutorial/pipeline.json doc/tutorial/kernel.c -o /tmp/tutorial/kernel.pesto.c
```

The output directory must exist. Pass `-q` to hide the log. Pesto writes two files:

```text
/tmp/tutorial/kernel.pesto.c
/tmp/tutorial/kernel.pesto.trahrhe.0.h
```

## 4. The generated code

`kernel.pesto.c` starts with the include of the header (`#include "kernel.pesto.trahrhe.0.h"`),
the `ceild`, `floord`, `min` and `max` helpers, and the tile counts:

```c
#ifndef DIV0
#define DIV0 8
#endif
/* DIV1, DIV2 and DIV3 likewise */
```

`DIV0`, `DIV1`, ... are the number of tiles along each tiled loop level. They default to 8 and
you set them at compile time with `-DDIV0=16`, without running pesto again.

The `#pragma scop` region becomes the following (shortened, the full lines are longer):

```c
ubt1 = DIV0 - 1;
t4_pcmax = g0_id2_t4_Ehrhart(n);
TARGET_VOL_L0 = t4_pcmax / DIV0;
lbp = 0; ubp = ubt1;
#pragma omp parallel for firstprivate(...) private(...)
for (t1 = lbp; t1 <= ubp; t1++) {
  lbt4 = g0_id2_t4_trahrhe_g0_id2_t4(max(1, t1 * TARGET_VOL_L0), n);
  ubt4 = g0_id2_t4_trahrhe_g0_id2_t4(min(t4_pcmax, (t1 + 1) * TARGET_VOL_L0), n) - 1;
  if (t1 == ubt1) { ubt4 = n - 1; }
  /* ... the same for the loops t2 and t3 ... */
  for (t4 = lbt4; t4 <= min(n - 1, ubt4); t4++)
    for (t5 = lbt5; t5 <= min(n - 1, ubt5); t5++)
      for (t6 = lbt6; t6 <= min(n - 1, ubt6); t6++)
        C[t4][t6] += A[t4][t5] * B[t5][t6];
}
```

- `t1`, `t2` and `t3` are the **tile loops**. They run over the `DIV0`, `DIV1` and `DIV2`
  tiles of the three dimensions. `t4`, `t5` and `t6` are the loops **inside a tile**, in which
  the statement of the kernel is unchanged apart from the new iterator names.
- `g0_id2_t4_Ehrhart(n)` is the number of iterations of the dimension `t4`. Dividing it by
  `DIV0` gives the target volume of a tile, `TARGET_VOL_L0`.
- `g0_id2_t4_trahrhe_g0_id2_t4(r, n)` is the inverse: the value of `t4` that holds the
  iteration of rank `r`. The tile `t1` therefore starts at the rank `t1 * TARGET_VOL_L0` and ends
  just before the rank of the next tile. The last tile goes to `n - 1` so that no iteration is lost
  to the rounding. These functions are in the generated header.
- The bounds of the inner levels (`t2`, `t3`) are computed from those of the outer ones, inside the
  loop, since the volume of a tile depends on the tile it sits in.
- `#pragma omp parallel for` is on the outer tile loop, which Pluto found parallel. As the tiles
  have the same volume, the threads have the same amount of work.

## 5. Compile, run, check

```bash
cd /tmp/tutorial
gcc -O2 -fopenmp kernel.pesto.c -o tiled -lm
gcc -O2 "$OLDPWD/doc/tutorial/kernel.c" -o baseline
./baseline > expected
for t in 1 2 4; do OMP_NUM_THREADS=$t ./tiled > actual && cmp expected actual && echo "ok, $t threads"; done
```

Both programs print the same values, so `cmp` is silent. The header is found because it is next to
the source file. To change the tile counts, recompile only:

```bash
gcc -O2 -fopenmp -DDIV0=4 -DDIV1=4 -DDIV2=4 kernel.pesto.c -o tiled4 -lm
```

If you change the kernel size with `-DN=500`, give it to both `gcc` commands.

## Where to go next

- Other tilings (hybrid, trapezoidal for stencils) and skewing:
  [utilities/configuration_examples/](../utilities/configuration_examples/).
- The options of every pass: [passes.md](passes.md) and [passes/](passes).
- Using pesto from C++, or writing a pass: [library.md](library.md).
