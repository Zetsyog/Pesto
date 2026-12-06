# TpzTilingPass

Trapezoidal tiling (`isl-tpz-tiling`).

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
