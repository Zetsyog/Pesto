# CloogCodegenPass

Generates the C code of the scop with CLooG (`codegen-cloog`). Every pipeline
that writes C ends with it, and pesto runs it alone when no configuration is
given.

Input: OpenScop IR or Clast IR. On OpenScop IR it first builds the clast itself,
with the options below. On Clast IR (after `param-tiling`, `isl-tpz-tiling`,
`codegen-clast` or `clast-custom-vec-pragma`) it prints that clast and ignores the
options.

```json
{
    "passes": [
        { "uuid": "pluto" },
        { "uuid": "codegen-cloog", "optFirstLevel": 8 }
    ]
}
```

### Options

The same options as [GenClastPass](GenClastPass.md) (`optFirstLevel`,
`optLastLevel`, `stopLevel`, `simpleHulls`, `firstUnrollDimension`, `backtrack`,
`convexHull`, `codegenContext`, `spreadEqualities`), with the same defaults. Any
other key is rejected with an error.

### Output

The generated code replaces the `#pragma scop` / `#pragma endscop` region of the
input file. Helper macros (`min`, `max`, `floord`, `ceild`) are expanded in
pesto's private preprocessing step, so the output does not depend on them.
Passes that need run-time support write header files next to the output and
include them, see [the stability notes](../stability.md#output-files).

## C++

`pesto::pass::CloogCodegenPass` takes these options as `CloogCodegenPass::Options` fields ([library.md](../library.md)):

| JSON key       | `Options` field                         |
| -------------- | --------------------------------------- |
| the clast keys | `gen_clast` (a `GenClastPass::Options`) |
