# The pesto library

libpesto (`pesto::pesto`, C++17) is what the `pesto` command is built on: a pass manager, the
passes of [passes.md](passes.md), and the intermediate representations they work on. Use it to
run passes from your own program, or to write new passes. [cmake.md](cmake.md) explains how to
link it.

> **The C++ API is experimental.** It may change in any release, 1.x included
> ([stability.md](stability.md)). The CMake targets and packages are stable.

The headers are under `<pesto/...>`, and the library's public link interface brings in those of
isl, OpenScop, CLooG, Pluto, PolyLib, trahrhe, spdlog and muparser
([polyhedral.md](polyhedral.md)).

## Running passes

```cpp
#include <pesto/PassManager.hpp>
#include <pesto/Bundle.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/PlutoPass.hpp>

osl_scop_p scop = ...; // from clan_scop_extract(), osl_scop_read(), ...

pesto::Bundle bundle(std::make_unique<pesto::ir::OpenScopIR>(scop)); // owns the scop

pesto::PassManager passes;
passes.add_pass(std::make_unique<pesto::pass::PlutoPass>());
bundle = passes.run(std::move(bundle));

auto *ir = dynamic_cast<pesto::ir::OpenScopIR *>(bundle.get_ir());
osl_scop_p optimized = ir->c_scop();
```

The complete program is [examples/fetchcontent/main.cpp](../examples/fetchcontent/main.cpp).

- **`pesto::Bundle`** ([Bundle.hpp](../lib/include/pesto/Bundle.hpp)) is the
  program as it goes through the passes: one IR (`get_ir()`, `set_ir()`), metadata that passes
  use to talk to each other (`bundle.metadata.get<T>()`, `set<T>()`, `has<T>()`), and
  by-products, the files a pass writes (`byproducts()`). It can be moved, not copied.
- **The IRs** (`pesto/ir/`): `OpenScopIR` holds an `osl_scop` (id `"openscop"`), `ClastIR` a
  CLooG AST (id `"clast"`). Scheduling passes work on OpenScop, tiling passes produce a clast,
  and code generation prints it.
- **`pesto::PassManager`** ([PassManager.hpp](../lib/include/pesto/PassManager.hpp)) runs its
  passes in order. Before each pass, it checks that the pass accepts the bundle's current IR, and
  throws `std::runtime_error` if not.
- **The passes** are the classes of `pesto/pass/`: `PlutoPass`, `TpzTilingPass`,
  `ParamTilingPass`, `CloogCodegenPass`, ... Each takes its configuration as a nested `Options`
  struct, `XPass(XPass::Options)`, with one field per JSON key of [passes.md](passes.md).
  A pass object can run on any number of bundles, one after the other.

The command line ([cli/src/](../cli/src)) builds its pipeline from the JSON configuration with
the same classes, and adds the steps around it: clan on the input, the preprocessor and
clang-format on the output. It is the reference for a complete source-to-source run.

## Writing a pass

A pass derives from `pesto::pass::IPass` ([pass/Pass.hpp](../lib/include/pesto/pass/Pass.hpp)):

```cpp
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/Pass.hpp>

class LoopStatsPass : public pesto::pass::IPass {
  public:
	LoopStatsPass() : IPass("loop-stats") {} // the name of its logger: "pass/loop-stats"

	pesto::Bundle apply(pesto::Bundle &&bundle) override {
		auto *ir = dynamic_cast<pesto::ir::OpenScopIR *>(bundle.get_ir());
		// ... read or change ir->c_scop(), or bundle.set_ir() another IR ...
		logger_->info("done");
		return std::move(bundle);
	}

	// Required: the default accepts no IR, and the PassManager would reject the pass.
	std::set<std::string> input_ir() const override {
		return {pesto::ir::OpenScopIR::get_id()};
	}
	std::string output_ir() const override {
		return pesto::ir::OpenScopIR::get_id();
	}
};
```

`apply` takes the bundle and returns it, changed or not. A pass that changes the IR's kind (as
`GenClastPass` turns OpenScop into a clast) replaces it with `bundle.set_ir()` and says so in
`output_ir()`.

A pass keeps no state from one `apply` to the next: the same object may be applied to many
bundles, and must give the same result as a fresh one. Keep per-run state in locals of `apply`,
and state that follows the program through the pipeline in `bundle.metadata`. `apply` must not
change the pass's options. Pass objects are not thread-safe.

[examples/custom-pass](../examples/custom-pass) builds such a pass outside the pesto tree, into
a shared library, and runs it after Pluto. To make a pass part of pesto itself (with a JSON
`uuid` for the command line), see [contributing.md](contributing.md) and the existing passes in
[lib/src/pass/](../lib/src/pass).

## Logging

pesto logs through spdlog, on stderr. Each pass and the pass manager have their own logger
(`pesto::log::get_logger("<name>")`).

```cpp
#include <pesto/log/logging.hpp>

pesto::log::set_level(spdlog::level::warn); // every pesto logger, existing or future
```

## Polyhedral libraries

`pesto::pesto` links the polyhedral libraries publicly, so a program that links it can call
isl, OpenScop, CLooG, Pluto, PolyLib or trahrhe directly, with the same library instances
libpesto uses. To use them without libpesto, see [polyhedral.md](polyhedral.md).
