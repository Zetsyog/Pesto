# DumpOslPass

Writes the current scop in OpenScop format, for debugging (`dump-osl`). It does
not change the scop.

Built with `PESTO_BUILD_PASSES`: it needs no optional library ([cmake.md](../cmake.md#optional-libraries-and-passes)).

Input and output: OpenScop IR. The pass can be used several times in a
pipeline; each run writes the next file.

```json
{
    "passes": [
        { "uuid": "dump-osl" },
        { "uuid": "pluto" },
        { "uuid": "dump-osl" },
        { "uuid": "codegen-cloog" }
    ]
}
```

The files are `dump.osl.0.scop`, `dump.osl.1.scop`, ... in the current working
directory, numbered in the order they are written across all `dump-osl`
entries of the pipeline. The pass takes no option.

## C++

`pesto::pass::DumpOslPass::Options::path_prefix` (default `"dump.osl"`, no JSON key) sets where
the files go ([library.md](../library.md)).
