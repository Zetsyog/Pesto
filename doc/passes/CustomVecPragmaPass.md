# CustomVecPragmaPass

Puts a user-chosen pragma in front of every loop marked vectorizable
(`clast-custom-vec-pragma`), for example the loops Pluto marks with `prevector`.

Built with `PESTO_BUILD_PASSES` and `PESTO_WITH_CLOOG` ([cmake.md](../cmake.md#optional-libraries-and-passes)).

Input and output: Clast IR, so it runs between a pass that produces a clast
(`param-tiling`, `isl-tpz-tiling`, `codegen-clast`) and `codegen-cloog`.

```json
{
    "passes": [
        { "uuid": "pluto", "options": { "tile": true, "prevector": true } },
        { "uuid": "param-tiling" },
        { "uuid": "clast-custom-vec-pragma", "pragma": "GCC ivdep" },
        { "uuid": "codegen-cloog" }
    ]
}
```

### `pragma`

Required. A string: the text of the pragma, written after `#pragma ` in the
generated code. For example `"GCC ivdep"`, `"omp simd"` or `"clang loop vectorize(enable)"`.

No other key is accepted.

## C++

`pesto::pass::CustomVecPragmaPass` takes these options as `CustomVecPragmaPass::Options` fields ([library.md](../library.md)):

| JSON key | `Options` field |
| -------- | --------------- |
| `pragma` | `pragma`        |
