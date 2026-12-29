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
agree. There are three IRs:

- **OpenScop IR**: the polyhedral representation of the scop, as extracted by
  clan. Scheduling passes (Pluto, skewing) work on it.
- **isl IR**: the scop as isl sets and maps, with its dependences and a schedule
  tree that follows the [schedule contract](schedule-contract.md). `to-isl` and
  `to-openscop` convert between it and OpenScop.
- **Clast IR**: CLooG's loop AST. Tiling passes produce it, and code generation
  prints it.

So a pipeline starts with OpenScop passes and ends with `codegen-cloog`. A pass
on the isl IR sits between a `to-isl` and a `to-openscop` pass: the pass manager
rejects a pipeline where one is missing, and its error names the pass to insert.

```mermaid
flowchart TD
    input(["C source with #pragma scop"])

    subgraph passes[" "]
        osl["<b>OpenScop IR</b><br/>param-context, pluto, skew, match, dump-osl"]
        isl["<b>isl IR</b><br/>passes on the schedule tree"]
        clast["<b>Clast IR</b><br/>clast-custom-vec-pragma"]
    end

    code["Generated scop code"]
    emit["Preprocess macros if any,<br/>replace the scop in the source"]
    output(["Transformed C source"])
    headers(["Generated headers<br/>(trahrhe, maxcut)"])

    input -->|"clan"| osl
    osl -->|"to-isl"| isl
    isl -->|"to-openscop"| osl
    osl -->|"codegen-clast, param-tiling<br/>or isl-tpz-tiling"| clast
    clast -->|"codegen-cloog"| code
    code --> emit
    emit --> output
    clast -.->|"tiling passes only"| headers
    headers -.->|"#include"| output
```

The frame is the JSON pipeline. Passes named in a box keep the IR, passes on an
arrow change it. `codegen-cloog` also accepts the OpenScop IR directly: it then
builds the Clast itself. With `--readscop`, an OpenScop file replaces the C
source, for analysis and dump pipelines only: assembling a C output needs the
original C input.

## Existing passes

| uuid                      | IR in → out         | Purpose                                                  | Doc                                                |
| ------------------------- | ------------------- | -------------------------------------------------------- | -------------------------------------------------- |
| `param-context`           | OpenScop → OpenScop | Constrain the parameters of the scop                     | [ParamContextPass](passes/ParamContextPass.md)     |
| `pluto`                   | OpenScop → OpenScop | Pluto scheduling, tiling and parallelization             | [PlutoPass](passes/PlutoPass.md)                   |
| `skew`                    | OpenScop → OpenScop | User-given skewing, before trapezoidal tiling            | [SkewPass](passes/SkewPass.md)                     |
| `match`                   | OpenScop → OpenScop | Choose a sub-pipeline from a condition on the scop       | [MatchCriteriaPass](passes/MatchCriteriaPass.md)   |
| `dump-osl`                | OpenScop → OpenScop | Write the scop to a file, for debugging                  | [DumpOslPass](passes/DumpOslPass.md)               |
| `to-isl`                  | OpenScop → isl      | Convert to the isl IR and its schedule tree              | [ToIslPass](passes/ToIslPass.md)                   |
| `to-openscop`             | isl → OpenScop      | Convert the isl IR back, with its parallel loops         | [ToOpenScopPass](passes/ToOpenScopPass.md)         |
| `codegen-clast`           | OpenScop → Clast    | Build the CLooG AST                                      | [GenClastPass](passes/GenClastPass.md)             |
| `param-tiling`            | OpenScop → Clast    | Parametric (algebraic, rectangular, scheduled) tiling    | [ParamTilingPass](passes/ParamTilingPass.md)       |
| `isl-tpz-tiling`          | OpenScop → Clast    | Trapezoidal tiling                                       | [TpzTilingPass](passes/TpzTilingPass.md)           |
| `clast-custom-vec-pragma` | Clast → Clast       | Put a pragma on vectorizable loops                       | [CustomVecPragmaPass](passes/CustomVecPragmaPass.md) |
| `codegen-cloog`           | OpenScop or Clast   | Generate the C code                                      | [CloogCodegenPass](passes/CloogCodegenPass.md)     |

Example pipelines are in
[utilities/configuration_examples/](../utilities/configuration_examples/) and
[test/regression/pipelines/](../test/regression/pipelines/).

## Using passes from C++

Every pass is a class of libpesto, configured by its `Options` struct (each page of
[passes/](passes/) maps its JSON keys to the fields; a JSON enum value such as
`"shout-and-die"` is the enumerator `kShoutAndDie`), and
`pesto::pipeline::load_pipeline()` builds the pipeline of a configuration file
as the command line does. See [library.md](library.md).

## Write your own pass

A pass derives from `pesto::pass::IPass` and implements `apply`, `input_irs` and
`output_ir` ([library.md](library.md#writing-a-pass)). To make a pass of pesto
itself available in configurations, write a pass builder in
[lib/src/pipeline/](../lib/src/pipeline/) (derive from
`pesto::pipeline::IPassBuilder`, validate the options with its `check_keys` /
`get_bool` / `get_enum` helpers) and register it in
`PassManagerBuilder::create_default`
([PassManagerBuilder.cpp](../lib/src/pipeline/PassManagerBuilder.cpp)).
