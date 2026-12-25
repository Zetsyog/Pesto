# ParamTilingPass

## PassBuilder configuration

Built with `PESTO_BUILD_PASSES`, `PESTO_WITH_TRAHRHE` and `PESTO_WITH_CLOOG` ([cmake.md](../cmake.md#optional-libraries-and-passes)).

Full and detailed json configuration optionss for this pass with default values.

```json
{
    "passes": [
        ...
        {
            "uuid": "param-tiling",
            "gen-trahrhe": false,
            "trahrhe-use-dichotomy": true,
            "bound-compute-method": "default", 
            "types": [
                "algebraic",
            ],
            "boundCorrectionStrategy": "no-correction",
            "skewed-tiles": "error",
            "volumeCheck": {
                "strategy": "no-check",
                "trigger": "never",
                "threshold": "DIV0 * 10"
            },
            "clast": {
                "optLastLevel": 1,
                "optFirstLevel": -1,
                "stopLevel": -1,
                "simpleHulls": false,
                "firstUnrollDimension": -1,
                "spreadEqualities": true,
                "backtrack": false,
                "codegenContext": 0
            }
        },
        ...
    ]
}
```

Detailed description of parameters.

### `uuid`

Unique identifier of the pass. Case sensitive.

### `gen-trahrhe`

_Boolean_. Default is `false`: set it to `true` to get the header.
Whether the program should call the trahrhe software to generate header C files.
Those definition files contains the trahrhe functions used to compute tile bounds. They are mandatory so the program can be compiled.
The only valid reason to set this to false, is if the header files already exists, or if they are computed by another mean.

### `trahrhe-use-dichotomy`

If true, trahrhe functions will do a dichotomic search over the ranking polynomials to find the coordinates of a given rank.
If false, ranking polynomials will be inverted and the header file will contain exact trahrhe expressions (closed-form roots), falling back to the dichotomic search where no exact root is found.

### `bound-compute-method`

Set how loop bounds will be computed. Default value is `fill-last`. Value must be either `default`, `fill-last` or `reduce-control`.
If we are looking at the `i` tile of the `N`-th dimension, with `i` going from `[0,Dn[` with `Dn` the number of tiles (i.e. the divider). It should have a target volume `Vn`
Its lower bound is called `lbi` and its upper bound is `ubi`

With the `fill-last` setting, we have
`lbi = trahrhe_i(max(1, i * Vn))` with i in `[0,Dn[`
and `ubi = trahrhe_i(min(Ehrhart(N), (i+1) * Vn)) - 1` with i in `[0,Dn - 1[` and
`ubi = ubN` when `i` equals `Dn`. `ubN` is the maximum value of this dimension.
`default` is strictly equivalent to `fill-last`.

To keep it simple, the `fill-last` method cut the tiles one unit before the target volume is reached, for each tiles. The last tile will be a bit bigger than the others, so the whole iteration domain is covered.
_TODO: plots_

The `reduce-control` method is the opposite.
`lbi = trahrhe_i(max(1, i * Vn)) + !!i` with i in `[0,Dn[` and
`ubi = trahrhe_i(min(Ehrhart(N), (i+1) * Vn))`
This way only the lower bound of the first tile will be at 0.

### `types`

_Array of string_. Default is `["algebraic"]`.
This array will define the type of tiling that will be done.
Accepted values are `algebraic`, `rectangular` and `last-dim-rect`.
This define for each tiled dimension the tiling type. If there is more tiled dimensions than items in the array, the last element will be used.
The `last-dim-rect` will perform algebraic tiling to all dimensions except for dimension that is the inner most in the inner loop nest. This last dimension will be tiled with a rectangular tiling.

`scheduled` (run-time scheduled tiling) is also accepted but **experimental**: it
is barely tested, gave no measured speedup, and prints a warning. See
[Skewed tiles](#skewed-tiles).

### `skewed-tiles`

_String_. Default is `"error"`.
What to do when Pluto skewed the tile loops (see [Skewed tiles](#skewed-tiles)):

- `error`: reject the scop with an error. Use `isl-tpz-tiling` for such kernels.
- `scheduled`: switch to the experimental run-time scheduled tiling, with a warning.

### `boundCorrectionStrategy`

_String_. Default is `no-correction`.
Allowed values: `no-correction`, `correct`, `shout-and-continue`, `shout-and-die`.

This options defines the behavior of the generated code if the computed tile bounds are not correct. Incorrect bounds are common to happen when the tile volume is too small compared to the divider.
This can be easily detected by comparing the upper and lower bounds of the tile.
Having a lower bound greater than the upper bound is an incorrect tile.

The `no-correction` strategy will not do any check, and will generate code that might crash or produce incorrect results.
All the other strategies add control code to chec the tile bounds.

The `shout-and-continue` strategy will print a warning message and continue the execution of the program. This might lead to incorrect results or crash later.

The `shout-and-die` strategy will print a warning message and exit immediately the program.

The `correct` strategy will try to correct the tile bounds by setting the upper bound to the lower bound. This does NOT guarantee that the program will be correct. But it should avoid some crashes.
This option should not be used in production code, but only for debugging purposes.

### `volumeCheck`

_Object_
Example:

```json
    ...
    "volumeCheck": {
        "trigger": "first-outer-iterator-dependency",
        "strategy": "dynamic-tile-until-threshold",
        "threshold": "2000"
    },
    ...

```

Allowed `trigger` values :

- `never`: volume check is never triggered
- `always`: volume check strategy is applied at every depth of each loop nest
- `first-outer-iterator-dependency`: the volume check strategy will only be applied to the outermost for that depend on an untiled outer iterator

Allowed `strategy` values:

- `no-check`: no volume check is done. _Might lead to incorrect program, or crash later_
- `check-and-die`: if volume is lower than threshold, then shout and exit program
- `check-and-warn`: if volume is lower than threshold, then warn. Program execution continues. _Might lead to incorrect program, or crash later_
- `no-tile-until-threshold`: no tiling will be done until the volume reaches the given `threshold`
- `dynamic-tile-until-threshold`: when target volume is under `threshold`, it will increase progressively the divider until it reaches the required volume.

### `clast`

Options of the clast generation run before tiling, see
[GenClastPass](GenClastPass.md). They are applied on top of this pass's presets
(`optFirstLevel: -1`, `optLastLevel: 1`, `codegenContext: 0`), so only the options
to change need to be given, e.g. `"clast": {"codegenContext": {"N": 16}}`.

### Validation

Any other key, a value of the wrong type, or an unknown enum value (in `types`,
`bound-compute-method`, `boundCorrectionStrategy`, `skewed-tiles` or `volumeCheck`) is rejected
with an error that names it.

### Skewed tiles

When Pluto skews the tile loops (stencils, for instance), the tiles of a level
depend on each other and algebraic or rectangular tiling cannot run them in
parallel. By default the pass rejects such a scop with an error: use
`isl-tpz-tiling` (trapezoidal tiling) for these kernels.

With `"skewed-tiles": "scheduled"`, the pass instead switches to `scheduled`
tiling for the two outermost tiled levels, whatever `types` says: their tiles are
ordered at run time. This path is an **experimental** leftover: it is barely
tested, gave no measured speedup over trapezoidal tiling, and prints a warning
when used. It needs a statement group with at least two tiled loops. A scop where
such a group has a single tiled loop (PolyBench trisolv, NPDP mcm, nw, sw,
triang) is rejected with an error instead of producing code that calls undefined
schedule functions.

### Statements the tile bounds do not cover

The pass rejects two more kinds of scops with an error, because it would
otherwise generate code that silently skips or repeats iterations:

- A statement group whose statements do not all run on the same iterations of
  the tiled loops. The tile volumes and bounds are computed on the domain of the
  innermost loop around the deepest statement only, so the iterations where only
  the other statements run would be skipped ("the first iterations would be
  skipped"). PolyBench nussinov and NPDP zuker are such scops: their `k` loop is
  empty at `j = i + 1`, where the other statements still run.
- A guard (or the bounds of an untiled loop) that uses the iterator of a tile
  loop the pass replaces ("a statement guard uses the tile loop iterator").
  Pluto places a statement in a tile with such a guard when it tiles it on
  another dimension than the loop around it, as in NPDP counting_im. Once the
  tile loop is parametric, the guard no longer selects the right tile.

### Scops Pluto does not tile

The pass makes the tile loops Pluto created parametric; it does not look for
tilable loops itself. Pluto tiles only permutable bands at least two loops wide.
When the dependences let it build only one-loop bands, Pluto leaves the schedule
untiled. The pass then logs the warning `No statement groups found, skipping
tiling` and outputs the code as Pluto scheduled it, with no `DIVn` dividers. This
is a warning, not an error: the program is correct, just untiled.

PolyBench symm, ludcmp and durbin are such scops: Pluto finds no tilable band in
them, so the `algebraic` and `hybrid` pipelines leave them untiled.

## C++

`pesto::pass::ParamTilingPass` takes these options as `ParamTilingPass::Options` fields ([library.md](../library.md)):

| JSON key                  | `Options` field                                                           |
| ------------------------- | ------------------------------------------------------------------------- |
| `gen-trahrhe`             | `should_gen_trahrhe`                                                      |
| `trahrhe-use-dichotomy`   | `should_use_trahrhe_dichotomy`                                            |
| `bound-compute-method`    | `bound_compute_method` (`BoundComputeMethod`; `"default"` is `kFillLast`) |
| `types`                   | `tiling_types` (`std::vector<TilingType>`)                                |
| `skewed-tiles`            | `skewed_tiles_policy` (`SkewedTilesPolicy`)                               |
| `boundCorrectionStrategy` | `bound_correction_strategy` (`BoundCorrectionStrategy`)                   |
| `volumeCheck.strategy`    | `volume_check_strategy` (`VolumeCheckStrategy`)                           |
| `volumeCheck.trigger`     | `volume_check_trigger` (`VolumeCheckTrigger`)                             |
| `volumeCheck.threshold`   | `volume_check_threshold`                                                  |
| `clast`                   | `gen_clast` (a `GenClastPass::Options`)                                   |
