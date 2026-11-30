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
            "clast": { "codegenContext": 0 }
        },
        ...
    ]
}
```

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
- there is no loop to tile.

Any other key, a value of the wrong type, or an unknown `reductionExtent` value
is rejected with an error that names it.
