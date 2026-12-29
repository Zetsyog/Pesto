# SkewPass

Rewrites the scattering of every statement with a user-given affine skewing
(`skew`). It is meant to prepare a scop for [trapezoidal tiling](TpzTilingPass.md):
the skewed dependence distance vectors must fall in the `(1,0)`-`(1,1)` cone,
and the pass checks this itself and fails with a precise message if they do not.

Built with `PESTO_BUILD_PASSES`: it needs no optional library ([cmake.md](../cmake.md#optional-libraries-and-passes)).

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

Parameters may also appear in the expression.

### `substitute`

Optional. A statement that lacks an iterator a target uses (PolyBench trisolv:
`x[i] = b[i]` before the `j` loop and `x[i] = x[i] / L[i][i]` after it, under
`x = i + j`) needs a value for it. `substitute` gives one: an array with one
object per statement, in source order (`{}` for a statement that needs
nothing), each mapping a missing iterator to an affine expression of the
statement's own iterators, the parameters and constants, in the same syntax as
`transform`.

```json
{ "uuid": "skew",
  "transform": ["x = i + j", "y = j"],
  "substitute": [ {"j": "0"}, {}, {"j": "i"} ] }
```

The statement then runs at that point of the sibling loop on the iterator,
ordered before the loop's own statements there if it comes before the loop in
the source, after them otherwise. Trapezoidal tiling runs it in the tile that
holds that point. This is the configuration of
[test/regression/pipelines/handtuned/polybench/trisolv.json](../../test/regression/pipelines/handtuned/polybench/trisolv.json).

Without `substitute`, the pass infers the values and warns, printing the
`substitute` array to paste into the configuration. A statement before the loop
takes the loop's first value (`j = 0` above), a statement after it the loop's
exit value, last + 1 (`j = i`). Inference only covers an iterator that a target
of the statement's own depth uses (`x` for a one-loop statement; `z = k` on a
two-loop statement leaves its third dimension alone, as before), and fails,
asking for `substitute`, when:

- no loop directly inside the statement's innermost loop iterates on it;
- several sibling loops do;
- the loop's first or last value is not a single affine expression of the
  enclosing iterators and the parameters (a `max` or `min` bound, for example).

When `substitute` is given, nothing is inferred: it must have one entry per
statement, and an entry may not give a value to an iterator the statement has.

No other key is accepted.

## C++

`pesto::pass::SkewPass` takes these options as `SkewPass::Options` fields ([library.md](../library.md)):

| JSON key     | `Options` field                                                                                          |
| ------------ | -------------------------------------------------------------------------------------------------------- |
| `transform`  | `transform` (one string per line); the constructor throws `std::runtime_error` on a line it cannot parse |
| `substitute` | `substitutions` (`std::optional`: unset lets the pass infer them)                                        |
