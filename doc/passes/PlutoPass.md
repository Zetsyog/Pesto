# Pluto Pass

The Pluto pass runs Pluto scheduling and transformation on OpenScop IR.

Built with `PESTO_BUILD_PASSES`, `PESTO_WITH_PLUTO` and `PESTO_WITH_CLOOG` ([cmake.md](../cmake.md#optional-libraries-and-passes)).

Pass UUID: `pluto`

## PassBuilder configuration

Configuration is done with a pass entry containing `uuid: "pluto"` and an optional `options` object.

```json
{
    "passes": [
        {
        "uuid": "pluto",
            "options": {
                "tile": true,
                "parallel": true,
                "prevector": true,
                "silent": true,
                "fuse": "smart",
                "tile-sizes": [32, 32]
            }
        }
    ]
}
```

If `options` is omitted, the pass uses Pluto defaults from the pass implementation and Pluto itself.

## Option value types

- Boolean options must be JSON booleans.
- Integer options must be JSON integers.
- `fuse` must be a string.
- `tile-sizes` must be an array of integers.

Invalid types raise `std::invalid_argument`.

## Supported boolean options

The following option keys are accepted as booleans:

- `tile`
- `intratileopt`
- `diamondtile`
- `per_cc_obj`
- `dynschedule`
- `dynschedule_graph_old`
- `dyn_trans_deps_tasks`
- `fulldiamondtile`
- `parallel`
- `innerpar`
- `unrolljam`
- `prevector`
- `rar`
- `delayed_cut`
- `hybridcut`
- `codegen_context`
- `scancount`
- `forceparallel`
- `multipar`
- `second_level_tile`
- `find_tile_sizes`
- `identity`
- `bee`
- `isldep`
- `candldep`
- `isldepaccesswise`
- `isldepcoalesce`
- `lastwriter`
- `nodepbound`
- `scalpriv`
- `pipsolve`
- `islsolve`
- `glpk`
- `gurobi`
- `lp`
- `dfp`
- `ilp`
- `lpcolour`
- `scc_cluster`
- `iss`
- `flic`

## Supported integer options

The following option keys are accepted as integers:

- `ft`
- `lt`
- `ufactor`
- `coeff_bound`
- `cache_size`
- `data_element_size`

## Special options

### `fuse`

`fuse` is a string with these recognized values:

- `none`
- `maximal`
- `smart`
- `typed`
- `hybrid`

Any other value is rejected with an error.

### `tile-sizes`

`tile-sizes` is an array of integers. It sets both Pluto tile size storage and length.
When it has fewer sizes than there are loops to tile, the last one is used for the others.

Example:

```json
{
    "uuid": "pluto",
    "options": {
        "tile": true,
        "tile-sizes": [64, 32, 16]
    }
}
```

## Aliases handled by the pass builder

The following keys are accepted and mapped to multiple internal options:

- `silent`: sets both `silent` and `quiet`
- `debug`: sets both `debug` and `moredebug`

## Accepted but intentionally ignored keys

These keys are recognized only to emit warnings and are not applied by this pass builder:

- `out_file`
- `cloogf`
- `cloogl`
- `cloogsh`
- `cloogbacktrack`
- `readscop`
- `pet`

## Unknown keys

Any other key, inside `options` or next to it, is rejected with an error that names it, and so is a
value of the wrong type. A typo never silently falls back to Pluto's default.

## Notes

- The pass operates on OpenScop IR.
- Pluto is run in place on the scop.
- `tile-sizes` defaults to `[32, 32, 32]`.
- pesto changes some of Pluto's defaults: `tile`, `diamondtile`, `parallel`, `prevector`,
  `unrolljam`, `identity` and `debug` are false, `isldep` and `silent` are true. The other keys
  keep Pluto's default when left out.

## C++

`pesto::pass::PlutoPass` takes these options as `PlutoPass::Options` fields ([library.md](../library.md)):

| JSON key                        | `Options` field                          |
| ------------------------------- | ---------------------------------------- |
| `options.check_legality`        | `should_check_legality`                  |
| `options.tile`                  | `pluto.should_tile`                      |
| `options.tile-sizes`            | `pluto.tile_sizes`                       |
| `options.diamondtile`           | `pluto.should_diamond_tile`              |
| `options.parallel`              | `pluto.should_parallelize`               |
| `options.prevector`             | `pluto.should_prevector`                 |
| `options.unrolljam`             | `pluto.should_unroll_jam`                |
| `options.identity`              | `pluto.should_use_identity`              |
| `options.isldep`                | `pluto.should_use_isl_dep`               |
| `options.silent`                | `pluto.is_silent`                        |
| `options.debug`                 | `pluto.is_debug`                         |
| `options.fuse`                  | `pluto.fuse`                             |
| `options.intratileopt`          | `pluto.should_optimize_intra_tile`       |
| `options.per_cc_obj`            | `pluto.should_use_per_cc_objective`      |
| `options.dynschedule`           | `pluto.should_schedule_dynamically`      |
| `options.dynschedule_graph_old` | `pluto.should_use_old_dynschedule_graph` |
| `options.dyn_trans_deps_tasks`  | `pluto.should_use_dyn_trans_deps_tasks`  |
| `options.fulldiamondtile`       | `pluto.should_full_diamond_tile`         |
| `options.innerpar`              | `pluto.should_parallelize_inner`         |
| `options.rar`                   | `pluto.should_consider_rar`              |
| `options.delayed_cut`           | `pluto.should_delay_cut`                 |
| `options.hybridcut`             | `pluto.should_hybrid_cut`                |
| `options.scancount`             | `pluto.should_scan_count`                |
| `options.forceparallel`         | `pluto.should_force_parallel`            |
| `options.multipar`              | `pluto.should_multi_parallelize`         |
| `options.second_level_tile`     | `pluto.should_tile_second_level`         |
| `options.find_tile_sizes`       | `pluto.should_find_tile_sizes`           |
| `options.bee`                   | `pluto.should_use_bee`                   |
| `options.candldep`              | `pluto.should_use_candl_dep`             |
| `options.isldepaccesswise`      | `pluto.should_use_isl_dep_access_wise`   |
| `options.isldepcoalesce`        | `pluto.should_coalesce_isl_dep`          |
| `options.lastwriter`            | `pluto.should_use_last_writer`           |
| `options.nodepbound`            | `pluto.should_drop_dep_bound`            |
| `options.scalpriv`              | `pluto.should_privatize_scalars`         |
| `options.pipsolve`              | `pluto.should_use_pip_solver`            |
| `options.islsolve`              | `pluto.should_use_isl_solver`            |
| `options.glpk`                  | `pluto.should_use_glpk`                  |
| `options.gurobi`                | `pluto.should_use_gurobi`                |
| `options.lp`                    | `pluto.should_use_lp`                    |
| `options.dfp`                   | `pluto.should_use_dfp`                   |
| `options.ilp`                   | `pluto.should_use_ilp`                   |
| `options.lpcolour`              | `pluto.should_use_lp_colour`             |
| `options.scc_cluster`           | `pluto.should_cluster_sccs`              |
| `options.iss`                   | `pluto.should_split_index_set`           |
| `options.flic`                  | `pluto.should_use_flic`                  |
| `options.codegen_context`       | `pluto.parameter_lower_bound`            |
| `options.ft`                    | `pluto.first_tiled_depth`                |
| `options.lt`                    | `pluto.last_tiled_depth`                 |
| `options.ufactor`               | `pluto.unroll_factor`                    |
| `options.coeff_bound`           | `pluto.coeff_bound`                      |
| `options.cache_size`            | `pluto.cache_size`                       |
| `options.data_element_size`     | `pluto.data_element_size`                |

`pluto` is a `pesto::PlutoWrapper::Options` (`<pesto/PlutoWrapper.hpp>`): plain fields have pesto's
default, and `std::optional` ones keep Pluto's when unset. `fuse` is a `PlutoWrapper::FusePolicy`
(`kNone`, `kMaximal`, `kSmart`, `kTyped`, `kHybrid`). `codegen_context` sets
`parameter_lower_bound` to 1 (true) or 0 (false): the generated code assumes every parameter is at
least that value.
