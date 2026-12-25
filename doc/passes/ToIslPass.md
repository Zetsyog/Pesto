# ToIslPass

Converts the scop to the isl IR (`to-isl`): the statements as isl sets and maps, their
dependences, and a schedule tree that follows the
[schedule contract](../schedule-contract.md).

Built with `PESTO_BUILD_PASSES`: it needs no optional library ([cmake.md](../cmake.md#optional-libraries-and-passes)).

Input: OpenScop IR. Output: isl IR. The pass takes no option.

```json
{
    "passes": [
        { "uuid": "pluto" },
        { "uuid": "to-isl" },
        { "uuid": "to-openscop" },
        { "uuid": "codegen-cloog" }
    ]
}
```

What it does:

- Converts the context, domains, scatterings and accesses exactly (`pesto::ir::to_isl`).
- Folds the tile dims that Pluto adds to the domains back into the schedule, so each statement
  iterates over its own iterators again.
- Computes the memory dependences (flow, anti, output) in the order of the scatterings.
- Builds the schedule tree from the scatterings: sequences for the scalar dims, permutable bands,
  coincident (parallel) members, and `"tile"` / `"point"` marks around Pluto's tile loops.

A scop that cannot be converted (malformed relations, a scattering that is not a function of its
domain) stops the pipeline with an error. When the log level is `debug`, the pass also checks the
contract and logs a warning for each violation.

No pass works on the isl IR yet, apart from `to-openscop`, which converts it back. Code generation
still runs on OpenScop.

## C++

`pesto::pass::ToIslPass` ([ToIslPass.hpp](../../lib/include/pesto/pass/ToIslPass.hpp)); the IR
is `pesto::ir::IslIR` ([IslIR.hpp](../../lib/include/pesto/ir/IslIR.hpp),
[library.md](../library.md)).
