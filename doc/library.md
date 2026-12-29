# The pesto library

libpesto (`pesto::pesto`, C++23) is what the `pesto` command is built on: a pass manager, the
passes of [passes.md](passes.md), and the intermediate representations they work on. Use it to
run passes from your own program, or to write new passes. [cmake.md](cmake.md) explains how to
link it, and [architecture.md](architecture.md) shows how its parts interact.

The C++ API is stable within 1.x: source compatible, with no ABI promise
([stability.md](stability.md#c-api-of-libpesto)). The headers are under `<pesto/...>`
(`<pesto/pesto.hpp>` includes them all), and the library's public link interface brings in those
of isl, OpenScop, CLooG, Pluto, PolyLib, trahrhe and spdlog ([polyhedral.md](polyhedral.md)).

A libpesto may be built without some of these libraries, and the passes that need them
([cmake.md](cmake.md#optional-libraries-and-passes)). `<pesto/config.hpp>` says what it has:
test `PESTO_HAS_PLUTO`, `PESTO_HAS_PASS_TPZ_TILING`, ... (each `1` or `0`) before using an
optional part, for code that must build against any libpesto.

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

auto &ir = bundle.ir<pesto::ir::OpenScopIR>(); // throws if the bundle holds another IR
osl_scop_p optimized = ir.scop();             // still owned by the bundle; ir.release() takes it
```

The complete program is [examples/fetchcontent/main.cpp](../examples/fetchcontent/main.cpp).

- **`pesto::Bundle`** ([Bundle.hpp](../lib/include/pesto/Bundle.hpp)) is the program as it
  goes through the passes: one IR (`ir<T>()`, `ir_as<T>()`, `set_ir()`), metadata that passes
  use to talk to each other (`bundle.metadata.get<T>()`, `set<T>()`, `has<T>()`), and
  by-products, the files a pass writes (`byproducts()`, or `byproducts_of<T>()` for one kind:
  `byproduct::HeaderFile`, the headers the output includes, `byproduct::SideSourceFile`, other
  files written next to it, `byproduct::OutputSourceFile`, the generated code). It can be
  moved, not copied.
- **The IRs** (`pesto/ir/`): `OpenScopIR` owns an `osl_scop` (`kId` `"openscop"`; `scop()`
  reads it, `release()` takes it back), `ClastIR` owns a CLooG AST and the CLooG objects it came
  from (`kId` `"clast"`; strings a pass puts in the AST go through `keep_alive()`), and `IslIR`
  holds the scop in isl (`kId` `"isl"`; see [the isl IR](#the-isl-ir)). Scheduling passes work on
  OpenScop, tiling passes produce a clast, and code generation prints it.
  `bundle.ir<T>()` returns the IR as a `T` and throws `std::runtime_error` if the bundle holds
  another one; `bundle.ir_as<T>()` returns null instead.
- **`pesto::PassManager`** ([PassManager.hpp](../lib/include/pesto/PassManager.hpp)) runs its
  passes in order. `add_pass()` throws `std::invalid_argument` when a pass cannot follow the
  previous one (its `input_irs()` lacks the previous `output_ir()`); `run()` checks the bundle's
  actual IR before each pass, and throws `std::runtime_error` on a mismatch.
- **The passes** are the classes of `pesto/pass/`: `PlutoPass`, `TpzTilingPass`,
  `ParamTilingPass`, `CloogCodegenPass`, ... Each takes its configuration as a nested `Options`
  struct, `XPass(XPass::Options)`, with one field per JSON key of [passes.md](passes.md).
  A pass object can run on any number of bundles, one after the other.

```cpp
// The fields not named keep their defaults, those of the JSON keys.
const pesto::pass::PlutoPass::Options scheduling{
	.pluto = {.should_tile = true, .should_parallelize = true}, // Pluto's own: "tile", "parallel"
};

pesto::pass::TpzTilingPass::Options tiling{.should_tile_reduction = false}; // "tileReduction": false
tiling.gen_clast.codegen_context = pesto::ParamConstraint(16);               // see below

passes.add_pass(std::make_unique<pesto::pass::PlutoPass>(scheduling));
passes.add_pass(std::make_unique<pesto::pass::TpzTilingPass>(tiling));
passes.add_pass(std::make_unique<pesto::pass::CloogCodegenPass>());
```

Set `Options` fields by name, with designated initializers or by assignment, never by position:
later 1.x releases may add fields ([stability.md](stability.md#c-api-of-libpesto)). A nested
`Options` written as `.gen_clast = {...}` starts from the defaults of its own type, not from those
of the enclosing field: `gen_clast` of the tiling passes defaults to
`GenClastPass::Options::for_tiling()`, so change its fields by assignment, as above.

`pesto::PlutoWrapper` (`<pesto/PlutoWrapper.hpp>`) runs Pluto alone, on an `osl_scop`, with the
same options: `pesto::PlutoWrapper(options).run(scop)`. Pluto's own structs (`PlutoContext`,
`PlutoOptions`) are not part of the API.

## Source to source, as the command line does

```cpp
#include <pesto/pipeline/load.hpp>
#include <pesto/source.hpp>

pesto::Bundle bundle = pesto::read_source("kernel.c", "kernel.pesto.c");   // clan
pesto::PassManager passes = pesto::pipeline::load_pipeline("pipeline.json"); // doc/passes.md
bundle = passes.run(std::move(bundle));
pesto::emit_source(bundle); // writes kernel.pesto.c
```

`read_source` (only with `PESTO_HAS_CLAN`) extracts the scop with clan and records where it is in the file
(`metadata::SourceRegion`) and both paths (`metadata::FileInfo`: tiling passes write their
headers next to the output, named after it, and throw `std::invalid_argument` when a bundle
without a `FileInfo` needs one). `load_pipeline` (or `load_pipeline_from_string`) reads the same JSON
as `pesto -c`, and throws `std::invalid_argument` on an invalid configuration. `emit_source`
expands the generated statements with the preprocessor (`EmitOptions::preprocessor`, `gcc` by
default) and writes the input file with its scop replaced; `EmitOptions::formatter` (for
instance `"clang-format"`) formats the result. The pipeline must end with `codegen-cloog`.

The command line ([cli/src/](../cli/src)) is these calls, plus its options and `--readscop`.

## Writing a pass

A pass derives from `pesto::pass::IPass` ([pass/Pass.hpp](../lib/include/pesto/pass/Pass.hpp)):

```cpp
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/Pass.hpp>

class LoopStatsPass : public pesto::pass::IPass {
  public:
	LoopStatsPass() : IPass("loop-stats") {} // the name of its logger: "pass/loop-stats"

	pesto::Bundle apply(pesto::Bundle &&bundle) override {
		auto &ir = bundle.ir<pesto::ir::OpenScopIR>();
		// ... read or change ir.scop(), or bundle.set_ir() another IR ...
		logger_->info("done");
		return std::move(bundle);
	}

	// The IRs the pass accepts, and the one it returns (std::nullopt: unknown or none).
	std::set<std::string_view> input_irs() const override {
		return {pesto::ir::OpenScopIR::kId};
	}
	std::optional<std::string_view> output_ir() const override {
		return pesto::ir::OpenScopIR::kId;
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

### OpenScop and isl

A pass that wants isl's view of an OpenScop scop (dependences, schedules, sets) converts it with
[ir/OslIsl.hpp](../lib/include/pesto/ir/OslIsl.hpp):

```cpp
#include <pesto/ir/OslIsl.hpp>

isl_ctx *ctx = isl_ctx_alloc();
{
	pesto::ir::IslScop isl = pesto::ir::to_isl(ctx, ir.scop()); // the scop is only read
	isl_union_map *reads = isl.reads();                       // a copy: the caller frees it
	isl_union_map *schedule = isl.schedule();
	// ... compute a new schedule ...
	pesto::ir::apply_schedule(ir.scop(), new_schedule); // replaces the scatterings only
	isl_union_map_free(reads);
	isl_union_map_free(schedule);
}
isl_ctx_free(ctx); // after every IslScop built in it
```

- Statement i (from 0, in scop order) is `S_<i>` in isl (`statement_name()`,
  `parse_statement_name()`). Its domain is `S_<i>[iterators]`, its scattering
  `S_<i>[iterators] -> [...]`, and each access `S_<i>[iterators] -> Array[subscripts]`, named
  after the scop's `arrays` extension.
- The conversion is exact: equalities and inequalities, local dimensions (as existentials), every
  part of a union, and integers of any size at GMP precision. `domain()`, `scattering()` and
  `access()` return a relation as the scop has it. `domains()`, `reads()`, `writes()` and
  `may_writes()` restrict them to the context and the statement domains.
- `IslScop` keeps the accesses of each statement in order, each with its type. The `set_*`
  functions replace one relation, and `to_osl()` writes all of them back into the scop, keeping
  its bodies and extensions. OpenScop -> isl -> OpenScop gives back the same statements,
  dimensions, names and accesses, and relations that describe the same sets. isl may simplify
  their rows.
- A malformed scop, or an isl object that does not fit it, throws `pesto::ir::ConversionError`
  (a `std::invalid_argument`). `to_osl()` and `apply_schedule()` then leave the scop as it was.

### The isl IR

`pesto::ir::IslIR` ([ir/IslIR.hpp](../lib/include/pesto/ir/IslIR.hpp)) is the IR the `to-isl`
pass makes from an OpenScop scop, and `to-openscop` turns back into one. It owns its `isl_ctx`
and, in it:

- `scop()`: the statements, an `IslScop` as above, with the tile dims Pluto adds to the domains
  folded into the scatterings;
- `dependences()`: the memory dependences (flow, anti, output) of the order the IR was built from,
  a copy the caller frees;
- `schedule()`: the schedule tree, which follows the [schedule contract](schedule-contract.md):
  sequences for scalar dims, permutable bands, coincident members, `"tile"` and `"point"` marks;
- `source()`: the OpenScop scop it came from, for the bodies, arrays and extensions.

A pass on the isl IR declares `IslIR::kId` as its input and output, reads the tree, and replaces
it with `set_schedule()`, which takes the new tree and checks that it covers the same domains:

```cpp
pesto::Bundle apply(pesto::Bundle &&bundle) override {
	auto &ir = bundle.ir<pesto::ir::IslIR>();
	isl_schedule *schedule = isl_schedule_copy(ir.schedule());
	// ... transform the tree; keep the contract ...
	ir.set_schedule(schedule);
	return std::move(bundle);
}
```

`pesto::ir::check_schedule_contract(ir)` lists what in the IR breaks the contract (an empty list
means it holds): run it in the tests of such a pass. In a pipeline, put the pass between `to-isl`
and `to-openscop`.

## Logging

pesto logs through spdlog, on stderr. Each pass and the pass manager have their own logger
(`pesto::log::get_logger("<name>")`). These loggers are pesto's own: they are not in spdlog's
registry, and pesto never changes spdlog's global level, so a program that uses spdlog itself
keeps its loggers and settings.

The spdlog pesto builds and installs uses `std::format` (`SPDLOG_USE_STD_FORMAT`), not fmt: log
calls take `std::format` strings, and a type logged with `{}` needs a `std::formatter`.

```cpp
#include <pesto/log/logging.hpp>

pesto::log::set_level(spdlog::level::warn); // every pesto logger, existing or future
pesto::log::set_sinks({my_sink});            // send pesto's messages to your own sinks
```

## Polyhedral libraries

`pesto::pesto` links the polyhedral libraries publicly, so a program that links it can call
isl, OpenScop, CLooG, Pluto, PolyLib or trahrhe directly, with the same library instances
libpesto uses. To use them without libpesto, see [polyhedral.md](polyhedral.md).
