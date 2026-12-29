# Architecture

How the parts of pesto fit together: what the `pesto` command does, what libpesto
does, and how the classes interact. [passes.md](passes.md) shows what happens to
the program inside a pipeline, and [library.md](library.md) how to use the classes.

## Command line and library

```mermaid
flowchart TD
    subgraph cli["pesto command"]
        main["main()"] --> CLI["CLI"]
        Options["Options"]
    end

    subgraph lib["libpesto&emsp;&emsp;&emsp;&emsp;&emsp;&emsp;&emsp;&emsp;&emsp;&emsp;&emsp;&emsp;&emsp;&emsp;&emsp;&emsp;"]
        read["read_source()"]
        load["load_pipeline()"]
        PM["PassManager"]
        emit["emit_source()"]
        subgraph priv[" "]
            PMB["PassManagerBuilder"]
            PB["Pass builders<br/>(IPassBuilder)"]
        end
        passes["Passes (IPass)"]
        Bundle[("Bundle")]
    end

    CLI --> Options
    CLI -->|"1"| read
    CLI -->|"2"| load
    CLI -->|"3: run()"| PM
    CLI -->|"4"| emit
    load --> PMB
    load -.->|"returns"| PM
    PMB -->|"one per uuid"| PB
    PB -.->|"creates"| passes
    PM -->|"apply() in order"| passes
    read -.->|"creates"| Bundle
    passes <-.->|"transform"| Bundle
    emit -.->|"reads"| Bundle
```

Solid arrows are calls, dotted arrows show what is created, read or changed. The
numbers give the order of the calls in `CLI::start()`.

The command is in [cli/src/](../cli/src). The public API of libpesto is in
[lib/include/pesto/](../lib/include/pesto). The inner frame is private code, in
[lib/src/pipeline/](../lib/src/pipeline): it turns the JSON configuration into passes.

The command line parses the options, checks the paths and calls the library. Any
program can make the same four calls: see
[library.md](library.md#source-to-source-as-the-command-line-does). Two cases differ:

- with `--readscop`, the CLI reads the OpenScop file itself instead of calling
  `read_source()`;
- without `--config`, the CLI adds a single `CloogCodegenPass` to the pass manager
  instead of calling `load_pipeline()`.

## Classes

```mermaid
classDiagram
    direction LR
    class PassManager {
        +add_pass(IPass)
        +run(Bundle) Bundle
    }
    class IPass {
        <<interface>>
        +apply(Bundle) Bundle
        +input_irs()
        +output_ir()
    }
    class Bundle {
        +metadata
        +ir()
        +set_ir()
        +add_byproduct()
    }
    class IR {
        <<interface>>
    }
    class IByProduct {
        <<interface>>
    }

    PassManager "1" *-- "*" IPass : runs in order
    IPass ..> Bundle : takes and returns
    Bundle *-- "0..1" IR
    Bundle *-- "1" MetadataContainer
    Bundle *-- "*" IByProduct
    IR <|-- OpenScopIR
    IR <|-- IslIR
    IR <|-- ClastIR
    IByProduct <|-- OutputSourceFile
    IByProduct <|-- HeaderFile
    IByProduct <|-- SideSourceFile
```

- The **`PassManager`** owns the passes, and checks that each one accepts the IR it
  is given.
- The **`Bundle`** is the program on its way through the passes: its current IR, the
  metadata (`FileInfo`, `SourceRegion`, `Macro`, `VarDecl`) that passes leave for
  later ones and for `emit_source()`, and the files the passes wrote.
- The **passes** are listed in [passes.md](passes.md#existing-passes). Some run
  others: `MatchCriteriaPass` runs the passes of the branch it chooses, and
  `ParamTilingPass`, `TpzTilingPass` and `CloogCodegenPass` (on the OpenScop IR) run
  `GenClastPass` to get a Clast.

## External libraries and programs

| Part of pesto                       | Uses                                                  |
| ----------------------------------- | ----------------------------------------------------- |
| `read_source()`                     | clan                                                  |
| `load_pipeline()`                   | nlohmann/json                                         |
| `emit_source()`                     | `gcc` (preprocessor), `clang-format` (with `--indent`) |
| `OpenScopIR`, `IslIR`, `ClastIR`    | OpenScop, OpenScop and isl, CLooG                     |
| `PlutoPass`, through `PlutoWrapper` | Pluto                                                 |
| `ParamTilingPass`, `TpzTilingPass`  | trahrhe, isl, CLooG                                   |
| `MatchCriteriaPass`                 | muParser                                              |

Some are optional: see [cmake.md](cmake.md#optional-libraries-and-passes).
