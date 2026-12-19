# The schedule contract of the isl IR

The isl IR (`pesto::ir::IslIR`, IR id `"isl"`, `<pesto/ir/IslIR.hpp>`) holds a scop as isl objects:
the context, the statement domains and accesses (a `pesto::ir::IslScop`), the dependences, and a
schedule tree (`isl_schedule`). This page lists what every schedule tree built by the `to-isl` pass
satisfies. Passes that read the isl IR can rely on it, and passes that write a schedule into it
must keep it.

`pesto::ir::check_schedule_contract(const IslIR &)` checks the contract. It returns one message
per violation, and an empty list means the contract holds. `to-isl` runs the checker when the log
level is `debug` and logs each violation as a warning.

## Statements

- Statement `k` (0-based, in OpenScop order) is the isl tuple `S_k`
  (`pesto::ir::statement_name(k)`). Its domain dims are named after the OpenScop iterators.
- **Domains hold the statements' own iterators only.** A tile dim is a domain dim that is a
  floor of the other dims. That means it is a single-valued function of them, the function
  involves an integer division, the dim takes part in no equality of the domain's affine hull,
  and the statement body does not name it. Pluto adds such dims (`fk0 = floor(t/32)`). `to-isl`
  folds each tile dim into the schedule, so the statement keeps its own iterators and the same
  execution order. Tiling lives in the schedule tree, not in the domains.
- Skewed iterators and other dims that are exact affine functions of the rest are not tile dims:
  either there is no division, or the dim is in an equality (`4t = fk0 + fk1` in
  `test/GTest/data/jac.scop`). They stay in the domain.

## Dependences

`IslIR::dependences()` gives the memory dependences. They are the pairs of instances that touch the
same array element, at least one of them writing (flow, anti and output, may-writes included), in
the order of the scatterings the IR was built from. They are computed once, when the IR is built,
and do not change with `set_schedule()`. A legal schedule respects all of them.

## The tree

1. **Root.** A domain node over all statement domains, intersected with the context. Below it
   comes a context node with the scop's context.
2. **Sequences.** At each scattering position (dimension), the builder looks at every statement
   under the current node. If the dim is the same constant for all of them, the dim is dropped.
   If it is constant for each statement but differs between them (the scalar dims of a 2d+1
   schedule), it becomes a sequence node, with one filter per value, in increasing order.
3. **Bands.** Every other run of dims becomes band nodes. A band member is never constant across
   all the instances under it: **bands hold no scalar dims**.
4. **Permutable.** Bands are split so that every band is permutable. A band is permutable when
   every dependence that reaches it uncarried (both ends below the band, equal on every outer
   node) has a non-negative distance on each of its members. A band whose first member already
   has a negative distance is a single-member band that is not permutable.
5. **Coincident.** A band member is coincident (its loop is parallel) exactly when every
   dependence that reaches the band uncarried has distance 0 on that member.
6. **Tiles.** A tiled loop nest is two nested bands, each under a mark node:

       mark "tile"
         band   floor(e_1/s_1), ..., floor(e_n/s_n)    (permutable)
           mark "point"
             band   e_1, ..., e_n                      (permutable)

   Each tile member is `floor(e/s)`, with an integer `s > 1`, of a distinct point member `e`, in
   every statement under the band. This is what `isl_schedule_band_tile` makes. The mark names
   are `"tile"` and `"point"`. `to-isl` finds tile/point pairs in the scatterings (Pluto's tile
   loops) and splits and marks the bands that way.
7. **Legality.** The schedule respects every dependence: in the flattened schedule
   (`isl_schedule_get_map`, padded with zeros to one dim count), the source of each dependence
   comes strictly before its target.

## Back to OpenScop

`to-openscop` writes the statements back with `pesto::ir::to_osl`, then the flattened schedule as
the scatterings. Tile dims stay folded: a tile loop is a scattering dim defined with a floor, which
is an OpenScop local dim. It also rebuilds the `loop` extension, with one OpenMP parallel loop per
band: the outermost coincident member that is not already inside a parallel loop. The private
variables are the deeper scattering dims. `codegen-cloog` then prints the same pragmas as after the
`pluto` pass.

## Stability

The IR id `"isl"`, the statement tuple names, the mark names and the rules above are part of the
1.x API ([stability.md](stability.md)). A later 1.x release may add rules that every schedule
already meets, but it does not drop or loosen a rule.
