# SkewPass

Rewrites the scattering of every statement with a user-given affine skewing
(`skew`). It is meant to prepare a scop for [trapezoidal tiling](TpzTilingPass.md):
the skewed dependence distance vectors must fall in the `(1,0)`-`(1,1)` cone,
and the pass checks this itself and fails with a precise message if they do not.

Input and output: OpenScop IR. The input scattering must be the identity, so run
Pluto with `"identity": true` (and no tiling) first.

```json
{
    "passes": [
        { "uuid": "pluto", "options": { "identity": true, "tile": false, "parallel": false } },
        { "uuid": "skew", "transform": ["x = j - i", "y = j", "z = k"] },
        { "uuid": "isl-tpz-tiling" },
        { "uuid": "codegen-cloog", "optFirstLevel": 8 }
    ]
}
```

A complete configuration is in
[utilities/configuration_examples/tpz_skew.json](../../utilities/configuration_examples/tpz_skew.json).

### `transform`

Required. An array of strings, one per new loop dimension, outermost first. Each
string is `<name> = <affine expression>`, where the expression is a sum of terms
`c*it`, `c it`, `it` or `c` (an integer constant), joined by `+` and `-`. The
iterators are the names of the original loop iterators of the C source.

The left-hand names (`x`, `y`, `z` above) are only labels; the generated loops
use pesto's own iterator names.

No other key is accepted.
