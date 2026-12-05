<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/pesto-logo/pesto-banner-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/pesto-logo/pesto-banner-light.svg">
  <img alt="pesto" src="assets/pesto-logo/pesto-banner-light.svg" width="160">
</picture>

# Passes

Like in a standard compiler, transformations are applied to code through passes.
A pipeline is the list of passes given in the JSON configuration (`--config`):

```json
{
    "passes": [
        { "uuid": "pluto" },
        { "uuid": "codegen-cloog" }
    ]
}
```

The configuration holds only the `passes` array. Each entry is an object whose
`uuid` selects the pass, and whose other keys are that pass's options. Unknown
keys, values of the wrong type and unknown enum values are rejected with an error
that names them: a configuration is never partly ignored.

## How passes fit together

Passes work on a `pesto::Bundle`: one intermediate representation (IR) of the
program plus metadata that passes use to talk to each other (macros, variable
declarations, generated header files). A pass declares which IR it accepts and
which one it produces, and the pass manager checks that consecutive passes
agree. There are two IRs:

- **OpenScop IR**: the polyhedral representation of the scop, as extracted by
  clan. Scheduling passes (Pluto, skewing) work on it.
- **Clast IR**: CLooG's loop AST. Tiling passes produce it, and code generation
  prints it.

So a pipeline starts with OpenScop passes and ends with `codegen-cloog`.

## Existing passes

| uuid                      | IR in → out         | Purpose                                                  | Doc                                                |
| ------------------------- | ------------------- | -------------------------------------------------------- | -------------------------------------------------- |
| `param-context`           | OpenScop → OpenScop | Constrain the parameters of the scop                     | [ParamContextPass](passes/ParamContextPass.md)     |
| `pluto`                   | OpenScop → OpenScop | Pluto scheduling, tiling and parallelization             | [PlutoPass](passes/PlutoPass.md)                   |
| `skew`                    | OpenScop → OpenScop | User-given skewing, before trapezoidal tiling            | [SkewPass](passes/SkewPass.md)                     |
| `match`                   | OpenScop → OpenScop | Choose a sub-pipeline from a condition on the scop       | [MatchCriteriaPass](passes/MatchCriteriaPass.md)   |
| `dump-osl`                | OpenScop → OpenScop | Write the scop to a file, for debugging                  | [DumpOslPass](passes/DumpOslPass.md)               |
| `codegen-clast`           | OpenScop → Clast    | Build the CLooG AST                                      | [GenClastPass](passes/GenClastPass.md)             |
| `param-tiling`            | OpenScop → Clast    | Parametric (algebraic, rectangular, scheduled) tiling    | [ParamTilingPass](passes/ParamTilingPass.md)       |
| `isl-tpz-tiling`          | OpenScop → Clast    | Trapezoidal tiling                                       | [TpzTilingPass](passes/TpzTilingPass.md)           |
| `clast-custom-vec-pragma` | Clast → Clast       | Put a pragma on vectorizable loops                       | [CustomVecPragmaPass](passes/CustomVecPragmaPass.md) |
| `codegen-cloog`           | OpenScop or Clast   | Generate the C code                                      | [CloogCodegenPass](passes/CloogCodegenPass.md)     |
| `dev-isl`                 | OpenScop → OpenScop | Experimental, not part of the stable interface           | [IslPass](passes/IslPass.md)                       |

Example pipelines are in
[utilities/configuration_examples/](../utilities/configuration_examples/) and
[test/regression/pipelines/](../test/regression/pipelines/).

## Using passes from C++

The library (`lib/`) is not installed and its C++ API is not stable yet (see
[stability.md](stability.md)). The CLI in [cli/src/CLI.cpp](../cli/src/CLI.cpp)
and the pass builders in [cli/src/passbuilder/](../cli/src/passbuilder/) show
how a bundle is built from a C file, how passes are created and run through a
`pesto::PassManager`, and how the output is written.

## Write your own pass

A pass derives from `pesto::pass::IPass` and implements `apply`, `inputIR` and
`outputIR`. To make it available in configurations, write a pass builder
(derive from `pesto::builder::IPassBuilder`, validate the options with its
`checkKeys` / `getBool` / `getEnum` helpers) and register it in
`PassManagerBuilder::createDefault` ([PMBuilder.cpp](../cli/src/passbuilder/PMBuilder.cpp)).
