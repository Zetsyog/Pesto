# Code conventions

The rules for pesto's C++ (and its few C files). New code follows them, and
[`utilities/check-style.sh`](../utilities/check-style.sh) checks most of them in CI
(`test:style`). Formatting itself is clang-format's job ([`.clang-format`](../.clang-format)).

## Names

| What                                   | Style                       | Example                                    |
| -------------------------------------- | --------------------------- | ------------------------------------------ |
| Types (class, struct, enum, alias)     | `PascalCase`                | `PassManager`, `ParamTilingPass::Options`  |
| Functions and methods                  | `snake_case`                | `add_pass()`, `ir_id()`                    |
| Variables and parameters               | `snake_case`                | `tile_sizes`, `bundle`                     |
| Public data members                    | `snake_case`                | `Options::tile_sizes`                      |
| Private and protected data members     | `snake_case_`               | `options_`, `logger_`                      |
| `constexpr`, and static-storage consts | `kPascalCase`               | `OpenScopIR::kId`, `kDefaultTileSize`      |
| Scoped enum values                     | `kPascalCase`               | `ParamTilingType::kRectangular`            |
| Namespaces                             | short `lower_case`          | `pesto::pass`, `pesto::ir`                 |
| Template parameters                    | `PascalCase`                | `template <typename T>`, `IRType`          |
| Macros                                 | `PESTO_UPPER_SNAKE`         | `PESTO_VERSION_MAJOR`                      |

- **Constants**: `kPascalCase` is for `constexpr` variables and for consts with static storage
  (namespace scope, `static` class members, `static` locals). A plain local `const` is a
  variable: `const auto n = ...;`.
- **Acronyms** keep their case inside a `PascalCase` name: `IR`, `OpenScopIR`, `ClastIR`.
- **Booleans are questions**: `is_parallel`, `has_reduction_`, `should_tile`, `can_hoist()`.
  This holds for the `Options` of passes too. Their JSON keys keep the names of
  [passes.md](passes.md), and each pass page maps a key to its field (`"tile"` →
  `should_tile`).
- **Macros**: avoid them. A `constexpr` or an inline function almost always does the job. When
  one is needed, it starts with `PESTO_`.
- **No Hungarian notation**: no `m_`, `p_`, `str`, `b` prefixes. The type is in the
  declaration.
- **Reserved names**: no name starts with an underscore followed by a capital letter, and none
  contains a double underscore. The C++ standard reserves them.
- **Abbreviations**: only the ones of the domain (`scop`, `ir`, `ctx`, `osl`, `isl`, `clast`,
  `div`). Write `statement_count`, not `stmtNb`.

The names of external C libraries (isl, OpenScop, CLooG, Pluto, trahrhe) are theirs: call
`osl_scop_clone()` as it is.

## Files

- C++ headers end in `.hpp` and start with `#pragma once`. C headers (`.h`) are only for code
  callable from C. Their functions start with `pesto_`, so they do not take the name of a
  function of the library they extend.
- A file that holds one class takes its name: `PassManager.hpp`, `PassManager.cpp`. Other files
  are `snake_case`: `logging.hpp`.
- **Directories mirror namespaces.** `pesto::ir::OpenScopIR` lives in
  `lib/include/pesto/ir/OpenScopIR.hpp` and `lib/src/ir/OpenScopIR.cpp`. Code in namespace
  `pesto` sits at the root of `pesto/`.
- **Public and private headers.** `lib/include/pesto/` is installed and is the API: it changes
  only as [stability.md](stability.md) allows. Headers needed by the implementation alone go
  next to the sources, in `lib/src/`. A public header holds what users call or derive from.
  Helper types, per-run state and private algorithms stay out of it.
- **No `using namespace` in headers.** In a `.cpp` file, a `using namespace` comes after the
  includes.
- Each header includes what it uses: it compiles on its own.

## C++23

pesto's code is C++23, within what GCC 14 implements: no `std::flat_map`, no modules. libc++
lacks `std::generator`, so it is not used either. Prefer:

- `std::format` and `std::print` to string concatenation and streams for building and printing
  text. A lone number stays `std::to_string(n)`. Streams stay where an API writes to an
  `std::ostream`.
- `std::ranges::` algorithms, and `contains` (`std::ranges::contains`, or the container's own),
  to iterator pairs and `find(...) != end()`.
- `std::views::enumerate` and `std::views::zip` to an index used only to reach elements.
- Designated initializers for aggregates such as `Options`: `{.should_tile = true}`.
- An explicit object parameter (`this Self &&self`) to a const and a non-const overload that
  only differ in constness.
- Concepts (`ir::ConcreteIR`, `std::derived_from`) to constrain the type parameters of the API.

Errors are exceptions: no `std::expected` in the API.

## What the check enforces

`utilities/check-style.sh` runs clang-tidy ([`.clang-tidy`](../.clang-tidy)) on the code of
`lib/`, `cli/` and `test/GTest/`, through the build tree's `compile_commands.json`. The
`examples/` are separate projects: they follow the conventions, but the check does not see them.

```bash
cmake -S . -B build
cmake --build build --target pesto-cli pesto_gtest
utilities/check-style.sh build -j 8   # extra arguments go to run-clang-tidy
```

| Rule                                                    | Checked by                                            |
| ------------------------------------------------------- | ----------------------------------------------------- |
| Case, prefixes and suffixes of the names table          | `readability-identifier-naming`                       |
| Reserved names (`_Capital`, `__`)                       | `bugprone-reserved-identifier`                        |
| Macros start with `PESTO_`, and only where needed       | `cppcoreguidelines-macro-usage`                       |
| `using namespace` in headers                            | `google-global-names-in-headers` and a grep           |
| `#pragma once`, `.hpp` for C++ headers                  | the script                                            |
| Booleans as questions, no Hungarian notation            | review: clang-tidy cannot tell them apart             |

`readability-identifier-naming` can rename a symbol and its uses:
`run-clang-tidy -p build -fix -checks='-*,readability-identifier-naming' <files>`. Review the
diff: it does not rename names in strings, docs or the JSON configurations.
