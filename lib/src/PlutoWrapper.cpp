/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pluto/osl_pluto.h>
#include <pluto/pluto.h>
#include <pluto/pluto_internal.h>
#include <pluto/program.h>

#include <pesto/PlutoWrapper.hpp>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <utility>

using pesto::PlutoWrapper;

namespace {

template <class T, class Field> void set_if(const std::optional<T> &value, Field &field) {
	if (value) {
		field = static_cast<Field>(*value);
	}
}

FusionType to_pluto(pesto::PlutoWrapper::FusePolicy fuse) {
	using FusePolicy = pesto::PlutoWrapper::FusePolicy;
	switch (fuse) {
	case FusePolicy::kNone:
		return kNoFuse;
	case FusePolicy::kMaximal:
		return kMaximalFuse;
	case FusePolicy::kSmart:
		return kSmartFuse;
	case FusePolicy::kTyped:
		return kTypedFuse;
	case FusePolicy::kHybrid:
		return kHybridFuse;
	}
	throw std::invalid_argument("PlutoWrapper: unknown fuse policy");
}

void set_tile_sizes(PlutoOptions &p, const std::vector<int> &sizes) {
	free(p.tile_sizes);
	p.tile_sizes_len = static_cast<int>(sizes.size());
	p.tile_sizes = static_cast<int *>(malloc(sizes.size() * sizeof(int)));
	std::copy(sizes.begin(), sizes.end(), p.tile_sizes);
}

void configure(PlutoOptions &p, const pesto::PlutoWrapper::Options &o) {
	p.silent = o.is_silent;
	p.quiet = o.is_silent;
	p.debug = o.is_debug;
	p.moredebug = o.is_debug;
	p.identity = o.should_use_identity;
	p.isldep = o.should_use_isl_dep;
	p.tile = o.should_tile;
	p.diamondtile = o.should_diamond_tile;
	p.parallel = o.should_parallelize;
	p.prevector = o.should_prevector;
	p.unrolljam = o.should_unroll_jam;
	set_tile_sizes(p, o.tile_sizes);

	if (o.fuse) {
		p.fuse = to_pluto(*o.fuse);
	}
	set_if(o.should_optimize_intra_tile, p.intratileopt);
	set_if(o.should_use_per_cc_objective, p.per_cc_obj);
	set_if(o.should_schedule_dynamically, p.dynschedule);
	set_if(o.should_use_old_dynschedule_graph, p.dynschedule_graph_old);
	set_if(o.should_use_dyn_trans_deps_tasks, p.dyn_trans_deps_tasks);
	set_if(o.should_full_diamond_tile, p.fulldiamondtile);
	set_if(o.should_parallelize_inner, p.innerpar);
	set_if(o.should_consider_rar, p.rar);
	set_if(o.should_delay_cut, p.delayed_cut);
	set_if(o.should_hybrid_cut, p.hybridcut);
	set_if(o.should_scan_count, p.scancount);
	set_if(o.should_force_parallel, p.forceparallel);
	set_if(o.should_multi_parallelize, p.multipar);
	set_if(o.should_tile_second_level, p.second_level_tile);
	set_if(o.should_find_tile_sizes, p.find_tile_sizes);
	set_if(o.should_use_bee, p.bee);
	set_if(o.should_use_candl_dep, p.candldep);
	set_if(o.should_use_isl_dep_access_wise, p.isldepaccesswise);
	set_if(o.should_coalesce_isl_dep, p.isldepcoalesce);
	set_if(o.should_use_last_writer, p.lastwriter);
	set_if(o.should_drop_dep_bound, p.nodepbound);
	set_if(o.should_privatize_scalars, p.scalpriv);
	set_if(o.should_use_pip_solver, p.pipsolve);
	set_if(o.should_use_isl_solver, p.islsolve);
	set_if(o.should_use_glpk, p.glpk);
	set_if(o.should_use_gurobi, p.gurobi);
	set_if(o.should_use_lp, p.lp);
	set_if(o.should_use_dfp, p.dfp);
	set_if(o.should_use_ilp, p.ilp);
	set_if(o.should_use_lp_colour, p.lpcolour);
	set_if(o.should_cluster_sccs, p.scc_cluster);
	set_if(o.should_split_index_set, p.iss);
	set_if(o.should_use_flic, p.flic);
	set_if(o.parameter_lower_bound, p.codegen_context);
	set_if(o.first_tiled_depth, p.ft);
	set_if(o.last_tiled_depth, p.lt);
	set_if(o.unroll_factor, p.ufactor);
	set_if(o.coeff_bound, p.coeff_bound);
	set_if(o.cache_size, p.cache_size);
	set_if(o.data_element_size, p.data_element_size);
}

struct ContextDeleter {
	void operator()(PlutoContext *context) const {
		pluto_context_free(context);
	}
};

struct ProgDeleter {
	void operator()(PlutoProg *prog) const {
		pluto_prog_free(prog);
	}
};

} // namespace

PlutoWrapper::PlutoWrapper() : PlutoWrapper(Options()) {}

PlutoWrapper::PlutoWrapper(Options options) : options_(std::move(options)) {
	if (options_.tile_sizes.empty() ||
		std::any_of(options_.tile_sizes.begin(), options_.tile_sizes.end(), [](int size) { return size <= 0; })) {
		throw std::invalid_argument("Tile sizes must be a nonempty list of strictly positive integers");
	}
}

void PlutoWrapper::run(osl_scop_p scop) const {
	// Pluto's OSL importer exits the process on these relations. Reject them
	// at the library boundary so callers get an actionable, catchable error.
	auto check = [](osl_relation_p relation) {
		for (; relation; relation = relation->next) {
			if (relation->nb_local_dims > 0) {
				throw std::invalid_argument(
					"Pluto does not support local dimensions (including non-unit loop strides)");
			}
		}
	};
	for (auto *stmt = scop->statement; stmt; stmt = stmt->next) {
		check(stmt->domain);
		check(stmt->scattering);
		for (auto *access = stmt->access; access; access = access->next)
			check(access->elt);
	}

	std::unique_ptr<PlutoContext, ContextDeleter> context(pluto_context_alloc());
	configure(*context->options, options_);
	pluto_options_validate(context->options);
	std::unique_ptr<PlutoProg, ProgDeleter> prog(osl_scop_to_pluto_prog(scop, context.get()));
	pluto_schedule_prog(prog.get());
	pluto_populate_scop(scop, prog.get(), context.get());
}
