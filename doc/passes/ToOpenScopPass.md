# ToOpenScopPass

Converts the isl IR back to OpenScop (`to-openscop`), so that OpenScop passes and `codegen-cloog`
can follow a pass that works on isl.

Built with `PESTO_BUILD_PASSES`: it needs no optional library ([cmake.md](../cmake.md#optional-libraries-and-passes)).

Input: isl IR. Output: OpenScop IR. The pass takes no option. See
[ToIslPass](ToIslPass.md) for an example pipeline.

What it does:

- Writes the statements back into the scop that `to-isl` read, keeping its bodies, arrays and
  extensions (`pesto::ir::to_osl`).
- Writes the schedule tree as the scatterings (`pesto::ir::apply_schedule`), one dim per band
  member and per sequence. Tile loops stay in the schedule as floor expressions (OpenScop local
  dims). They are not put back into the domains.
- Replaces the `loop` extension with the parallel loops of the tree: for each band, the outermost
  coincident member that is not already inside a parallel loop, with the deeper scattering dims
  private. `codegen-cloog` prints an OpenMP `parallel for` on each of them.
- Declares the scattering dims and the `lbp, ubp`, `lbv, ubv` and `lb, ub` bounds in the
  generated code, as the `pluto` pass does.

`to-isl` followed by `to-openscop` keeps the execution order of every statement instance. After
`pluto`, the generated code keeps Pluto's tile loops and OpenMP pragmas.

## C++

`pesto::pass::ToOpenScopPass`
([ToOpenScopPass.hpp](../../lib/include/pesto/pass/ToOpenScopPass.hpp)).
