# TpzTilingPass

Trapezoidal tiling (`isl-tpz-tiling`).

Built with `PESTO_BUILD_PASSES`, `PESTO_WITH_TRAHRHE` and `PESTO_WITH_CLOOG` ([cmake.md](../cmake.md#optional-libraries-and-passes)).

```json
{
    "passes": [
        ...
        {
            "uuid": "isl-tpz-tiling",
            "useMinVolume": false,
            "tileReduction": true,
            "reductionExtent": "auto",
            "maxcut": "script",
            "clast": { "codegenContext": 0 }
        },
        ...
    ]
}
```

### Tiled levels

The pass tiles up to three loops of the nest:

- the **gap** `t1`, outermost and sequential, cut into bands (`zt1`, `DIV0`);
- the **point** loop `t2`, the parallel front, cut into trapezoids (`zt2`,
  `DIV1` slices of equal volume);
- a third loop `t3`, cut into rectangles (`zt3`, `DIV2`).

A pure stencil (jacobi, heat-3d, seidel-2d) stacks the three tile loops above
the point loops: `zt1 → zt2 → zt3 → t1 → t2 → t3`. A tile is then a 3-D block,
which keeps its data in cache across the gap steps.

### Reductions

A kernel has a reduction when its deepest loop accumulates into one memory
cell: the same cell is written again along `t3` while `t1` and `t2` stay fixed,
as in NPDP's `c[i][j] = max(c[i][j], ...)` or lu's update over `k`. An in-place
recurrence that moves from cell to cell along `t3`, such as seidel-2d's
`A[i][j-1] → A[i][j]`, is not a reduction.

The reduction tile loop `zt3` has two possible places:

- **above the gap**, as for a stencil;
- **under the gap**: `zt1 → zt2 → t1 → zt3 → t2 → t3`. `zt3` wraps only the
  reduction nest, inside each gap step. The statements around the reduction
  (initialization, finalization such as cholesky's divide) are split out of it,
  so they run once per point instead of once per `zt3` tile. Because of the
  split, the reduction tiles are aligned on the point.

#### `tileReduction`

`true` (default) tiles the reduction. `false` leaves `t3` untiled. The point
loop body is then not split, so its accumulators can stay in registers. On nw
and sw, the split costs more than the tiling brings.

#### `reductionTileAboveGap`

Where the reduction tile goes. Left out (the default), the pass chooses: under
the gap when tiling `t3` above it would reorder dependences that also move
along `t1` or `t2`, or when the point loop body has statements beside the
reduction. Otherwise above the gap. If the under-gap split is not legal, the
reduction is not tiled.

- `true` forces above the gap. When the point loop body needs a split, the pass
  warns and does not tile the reduction instead: above the gap, the
  finalization would run once per tile.
- `false` forces under the gap, with a warning when the legality test says
  otherwise.

A reduction that writes a scalar is never tiled. The option has no effect on a
kernel without a reduction.

### `maxcut`

Where `max_cut_volume()` comes from. The generated code calls it once per band to
size the slices: it is the largest number of points in a window of `DIV0`
columns of the band.

- `"script"` (default): the generated code includes `maxcut.h`, which pesto does
  not write. A comment gives the `utilities/gen_maxcut.py` command that builds it,
  for one `DIV0` and, in practice, one set of parameter values. Its value is an
  upper bound from barvinok, which can be below the true maximum on some domains
  (with a parity constraint, for example).
- `"trahrhe"`: pesto writes `<stem>.maxcut.h` next to the output with Trahrhe
  (`trahrhe_generate_maxcut_header()`) and includes it. The function takes the
  parameters, the band and the band height (`DIV0` times the gap stride), so one
  header holds for every `DIV0` and every parameter value, without Python or
  `iscc`. The maximum is exact (a loop over the window positions).

Any other value is an error.

### `reductionExtent`

How the domain counted by Trahrhe bounds the reduction dimension `t_red`. The
same domain sets the slice bounds, so it decides both load balance and
correctness.

- `"auto"` (default): the deepest statements' real extent (e.g. `0 <= t3 < t2`)
  when the reduction is non-empty at every outer point, as on nw and sw.
  Otherwise `0 <= t_red <= t_outer`.
- `"tight"`: always the real extent. Slices are better balanced, but where the
  reduction is empty the outer points are dropped: on cholesky this loses the
  `t2 = 0` column and gives wrong results. The pass warns in that case and
  suggests `"auto"` or `"wide"`. lu, mcc, and PolyBench nussinov also trigger
  the warning, yet are correct with `"tight"`.
- `"wide"`: always `0 <= t_red <= t_outer`.

Any other value is an error.

### `clast`

Options of the clast generation run before tiling, see
[GenClastPass](GenClastPass.md). They are applied on top of this pass's presets
(`optFirstLevel: -1`, `optLastLevel: 1`, `codegenContext: 0`), so only the options
to change need to be given.

`optFirstLevel` must stay `-1`: CLooG separation duplicates the point loops, the
pass would tile only one copy, and the code would be wrong. A value `>= 0`, or a
per-statement list with one, is rejected with an error.

`codegenContext` used to be hardcoded to "every parameter `>= 10`". It now
defaults to `>= 0`. For the old behaviour, set
`"clast": {"codegenContext": 10}`.

### Rejected scops

The pass fails with "Trapezoidal tiling cannot be performed on this scop" when:

- the scop has several top-level loops (several nests, or one nest that CLooG
  splits at a condition on the outer iterator): only one would be tiled;
- the dependence distances, projected on the two tiled dimensions, leave the
  `(1,0)`-`(1,1)` cone (for example a reduction along the inner dimension, as in
  PolyBench mvt or gemm after Pluto);
- there is no loop to tile;
- a statement outside the point loop (before or after it in the gap loop) has
  no single point coordinate as a function of the gap iterator, and is not
  after every point loop.

A kernel whose dependences leave the cone may fit it after a
[skew](SkewPass.md): PolyBench trisolv's reduction along `j` does with
`x = i + j, y = j`. Statements outside the point loop, such as trisolv's
initialization and division, run in the tile that holds their point
coordinate.

Any other key, a value of the wrong type, or an unknown `reductionExtent` value
is rejected with an error that names it.

## C++

`pesto::pass::TpzTilingPass` takes these options as `TpzTilingPass::Options` fields ([library.md](../library.md)):

| JSON key                | `Options` field                                                                 |
| ----------------------- | ------------------------------------------------------------------------------- |
| `useMinVolume`          | `should_use_min_volume`                                                         |
| `tileReduction`         | `should_tile_reduction`                                                         |
| `reductionTileAboveGap` | `should_tile_reduction_above_gap` (`std::optional`: unset lets the pass choose) |
| `reductionExtent`       | `reduction_extent` (`ReductionExtent`)                                          |
| `maxcut`                | `maxcut_source` (`MaxcutSource`)                                                |
| `clast`                 | `gen_clast` (a `GenClastPass::Options`)                                         |
