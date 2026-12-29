# MatchCriteriaPass

Runs one of two sub-pipelines depending on a condition on the scop (`match`).
It lets a single configuration handle kernels of different shapes.

Built with `PESTO_BUILD_PASSES` and `PESTO_WITH_MUPARSER` ([cmake.md](../cmake.md#optional-libraries-and-passes)).

Input and output: OpenScop IR. The pass declares OpenScop IR as its output, so
keep code generation (`codegen-cloog`, tiling passes that produce a clast) after
`match`, not inside a branch.

```json
{
    "passes": [
        {
            "uuid": "match",
            "criteria": "scop_max_it >= 3",
            "then": [ { "uuid": "pluto", "options": { "tile": true } } ],
            "else": [ { "uuid": "pluto", "options": { "tile": false } } ]
        },
        { "uuid": "codegen-cloog" }
    ]
}
```

### `criteria`

Required. A string, evaluated with [muparser](https://beltoforion.de/en/muparser/)
syntax. A nonzero result selects `then`, zero selects `else`. The variables are:

| Variable      | Value                                               |
| ------------- | --------------------------------------------------- |
| `scop_max_it` | the largest number of loop iterators of a statement |
| `stmt_nb`     | the number of statements in the scop                |

### `then`, `else`

Optional. Arrays of pass objects, in the same format as the top-level `passes`.
A missing branch does nothing.

No other key is accepted.

## C++

`pesto::pass::MatchCriteriaPass` takes these options as `MatchCriteriaPass::Options` fields ([library.md](../library.md)):

| JSON key   | `Options` field |
| ---------- | --------------- |
| `criteria` | `criteria`      |

`then` and `else` are not options: add their passes with `add_then_pass()` and `add_else_pass()`.
