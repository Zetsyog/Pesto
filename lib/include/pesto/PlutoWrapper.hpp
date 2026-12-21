/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <optional>
#include <vector>

#include <osl/scop.h>

namespace pesto {

/**
 * Runs the Pluto polyhedral scheduler on an OpenScop scop, in place. Usable on its own or
 * through pass::PlutoPass.
 *
 * Pluto's own structs (PlutoContext, PlutoOptions) stay out of this API: each run() makes and
 * frees its own Pluto context, set from Options.
 */
class PlutoWrapper {
  public:
	/** Pluto's "fuse": its loop fusion heuristic. */
	enum class FusePolicy { kNone, kMaximal, kSmart, kTyped, kHybrid };

	/**
	 * Pluto's options, one field per key of the "options" object of the `pluto` pass
	 * (doc/passes/PlutoPass.md), named after Pluto's options. Plain fields have pesto's default;
	 * for an std::optional field, unset keeps Pluto's own default.
	 */
	struct Options {
		/** "tile". */
		bool should_tile = false;
		/** "tile-sizes": one per tiled level, the last one for the deeper levels. Strictly positive. */
		std::vector<int> tile_sizes = {32, 32, 32};
		/** "diamondtile". */
		bool should_diamond_tile = false;
		/** "parallel". */
		bool should_parallelize = false;
		/** "prevector". */
		bool should_prevector = false;
		/** "unrolljam". */
		bool should_unroll_jam = false;
		/** "identity". */
		bool should_use_identity = false;
		/** "isldep". */
		bool should_use_isl_dep = true;
		/** "silent": Pluto's silent and quiet. PlutoPass also silences Pluto when pesto's info logs are off. */
		bool is_silent = true;
		/** "debug": Pluto's debug and moredebug (on stdout). */
		bool is_debug = false;

		/** "fuse". */
		std::optional<FusePolicy> fuse;
		/** "intratileopt". */
		std::optional<bool> should_optimize_intra_tile;
		/** "per_cc_obj". */
		std::optional<bool> should_use_per_cc_objective;
		/** "dynschedule". */
		std::optional<bool> should_schedule_dynamically;
		/** "dynschedule_graph_old". */
		std::optional<bool> should_use_old_dynschedule_graph;
		/** "dyn_trans_deps_tasks". */
		std::optional<bool> should_use_dyn_trans_deps_tasks;
		/** "fulldiamondtile". */
		std::optional<bool> should_full_diamond_tile;
		/** "innerpar". */
		std::optional<bool> should_parallelize_inner;
		/** "rar". */
		std::optional<bool> should_consider_rar;
		/** "delayed_cut". */
		std::optional<bool> should_delay_cut;
		/** "hybridcut". */
		std::optional<bool> should_hybrid_cut;
		/** "scancount". */
		std::optional<bool> should_scan_count;
		/** "forceparallel". */
		std::optional<bool> should_force_parallel;
		/** "multipar". */
		std::optional<bool> should_multi_parallelize;
		/** "second_level_tile". */
		std::optional<bool> should_tile_second_level;
		/** "find_tile_sizes". */
		std::optional<bool> should_find_tile_sizes;
		/** "bee". */
		std::optional<bool> should_use_bee;
		/** "candldep". */
		std::optional<bool> should_use_candl_dep;
		/** "isldepaccesswise". */
		std::optional<bool> should_use_isl_dep_access_wise;
		/** "isldepcoalesce". */
		std::optional<bool> should_coalesce_isl_dep;
		/** "lastwriter". */
		std::optional<bool> should_use_last_writer;
		/** "nodepbound". */
		std::optional<bool> should_drop_dep_bound;
		/** "scalpriv". */
		std::optional<bool> should_privatize_scalars;
		/** "pipsolve". */
		std::optional<bool> should_use_pip_solver;
		/** "islsolve". */
		std::optional<bool> should_use_isl_solver;
		/** "glpk". */
		std::optional<bool> should_use_glpk;
		/** "gurobi". */
		std::optional<bool> should_use_gurobi;
		/** "lp". */
		std::optional<bool> should_use_lp;
		/** "dfp". */
		std::optional<bool> should_use_dfp;
		/** "ilp". */
		std::optional<bool> should_use_ilp;
		/** "lpcolour". */
		std::optional<bool> should_use_lp_colour;
		/** "scc_cluster". */
		std::optional<bool> should_cluster_sccs;
		/** "iss". */
		std::optional<bool> should_split_index_set;
		/** "flic". */
		std::optional<bool> should_use_flic;

		/**
		 * "codegen_context": the generated code assumes every parameter is at least this value.
		 * The JSON key is a boolean: true sets 1, false sets 0.
		 */
		std::optional<int> parameter_lower_bound;
		/** "ft": the first depth to tile, from 0. */
		std::optional<int> first_tiled_depth;
		/** "lt": the last depth to tile, from 0. */
		std::optional<int> last_tiled_depth;
		/** "ufactor": the unroll-jam factor. */
		std::optional<int> unroll_factor;
		/** "coeff_bound". */
		std::optional<int> coeff_bound;
		/** "cache_size". */
		std::optional<int> cache_size;
		/** "data_element_size". */
		std::optional<int> data_element_size;
	};

	PlutoWrapper();
	/** Throws std::invalid_argument when there is no tile size, or one is not strictly positive. */
	explicit PlutoWrapper(Options options);

	const Options &options() const {
		return options_;
	}

	/**
	 * Schedules `scop` with Pluto, in place. Throws std::invalid_argument on relations that
	 * Pluto cannot import: local dimensions in a domain or a scattering (as from non-unit loop
	 * strides), or in an access (as from `a[i % 4]`) with should_use_candl_dep. Thread-compatible:
	 * a const PlutoWrapper may run on several scops, one at a time.
	 */
	void run(osl_scop_p scop) const;

  private:
	Options options_;
};

} // namespace pesto
