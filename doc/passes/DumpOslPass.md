# DumpOslPass

Writes the current scop in OpenScop format, for debugging (`dump-osl`). It does
not change the scop.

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
directory (one counter per `dump-osl` entry). The pass takes no option.
