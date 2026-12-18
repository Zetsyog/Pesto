/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "pipeline/PlutoPB.hpp"

#include <algorithm>
#include <optional>
#include <vector>

#include <pesto/PlutoWrapper.hpp>
#include <pesto/pass/PlutoPass.hpp>

using namespace pesto::pipeline;
using pesto::pass::PlutoPass;

namespace {

using Options = pesto::PlutoWrapper::Options;

/* The Pluto options whose JSON value goes into an Options field as it is. */
const std::vector<std::pair<const char *, bool Options::*>> kBoolKeys = {
	{"tile", &Options::should_tile},
	{"diamondtile", &Options::should_diamond_tile},
	{"parallel", &Options::should_parallelize},
	{"prevector", &Options::should_prevector},
	{"unrolljam", &Options::should_unroll_jam},
	{"identity", &Options::should_use_identity},
	{"isldep", &Options::should_use_isl_dep},
	{"silent", &Options::is_silent},
	{"debug", &Options::is_debug},
};

const std::vector<std::pair<const char *, std::optional<bool> Options::*>> kOptionalBoolKeys = {
	{"intratileopt", &Options::should_optimize_intra_tile},
	{"per_cc_obj", &Options::should_use_per_cc_objective},
	{"dynschedule", &Options::should_schedule_dynamically},
	{"dynschedule_graph_old", &Options::should_use_old_dynschedule_graph},
	{"dyn_trans_deps_tasks", &Options::should_use_dyn_trans_deps_tasks},
	{"fulldiamondtile", &Options::should_full_diamond_tile},
	{"innerpar", &Options::should_parallelize_inner},
	{"rar", &Options::should_consider_rar},
	{"delayed_cut", &Options::should_delay_cut},
	{"hybridcut", &Options::should_hybrid_cut},
	{"scancount", &Options::should_scan_count},
	{"forceparallel", &Options::should_force_parallel},
	{"multipar", &Options::should_multi_parallelize},
	{"second_level_tile", &Options::should_tile_second_level},
	{"find_tile_sizes", &Options::should_find_tile_sizes},
	{"bee", &Options::should_use_bee},
	{"candldep", &Options::should_use_candl_dep},
	{"isldepaccesswise", &Options::should_use_isl_dep_access_wise},
	{"isldepcoalesce", &Options::should_coalesce_isl_dep},
	{"lastwriter", &Options::should_use_last_writer},
	{"nodepbound", &Options::should_drop_dep_bound},
	{"scalpriv", &Options::should_privatize_scalars},
	{"pipsolve", &Options::should_use_pip_solver},
	{"islsolve", &Options::should_use_isl_solver},
	{"glpk", &Options::should_use_glpk},
	{"gurobi", &Options::should_use_gurobi},
	{"lp", &Options::should_use_lp},
	{"dfp", &Options::should_use_dfp},
	{"ilp", &Options::should_use_ilp},
	{"lpcolour", &Options::should_use_lp_colour},
	{"scc_cluster", &Options::should_cluster_sccs},
	{"iss", &Options::should_split_index_set},
	{"flic", &Options::should_use_flic},
};

const std::vector<std::pair<const char *, std::optional<int> Options::*>> kOptionalIntKeys = {
	{"ft", &Options::first_tiled_depth},  {"lt", &Options::last_tiled_depth},
	{"ufactor", &Options::unroll_factor}, {"coeff_bound", &Options::coeff_bound},
	{"cache_size", &Options::cache_size}, {"data_element_size", &Options::data_element_size},
};

template <class Field>
Field Options::*find_key(const std::vector<std::pair<const char *, Field Options::*>> &keys, const std::string &key) {
	auto it = std::find_if(keys.begin(), keys.end(), [&](const auto &entry) { return key == entry.first; });
	return it == keys.end() ? nullptr : it->second;
}

} // namespace

PlutoPB::PlutoPB() {
	logger_ = log::get_logger("pb/pluto");
}

PlutoPB::~PlutoPB() {}

std::unique_ptr<pesto::pass::IPass> PlutoPB::build(PassManagerBuilder &builder, const Json &j) {
	(void)builder;

	const std::string &uuid = get_id();
	check_keys(uuid, j, {"options"});
	if (!j.contains("options")) {
		return std::make_unique<PlutoPass>();
	}

	const auto &json_options = j["options"];
	if (!json_options.is_object()) {
		config_error(uuid, "'options' must be a JSON object");
	}

	PlutoPass::Options options;
	for (const auto &[key, val] : json_options.items()) {
		if (key == "check_legality") {
			options.should_check_legality = get_bool(uuid, key, val);
		} else if (auto field = find_key(kBoolKeys, key)) {
			options.pluto.*field = get_bool(uuid, key, val);
		} else if (auto optional_field = find_key(kOptionalBoolKeys, key)) {
			options.pluto.*optional_field = get_bool(uuid, key, val);
		} else if (auto int_field = find_key(kOptionalIntKeys, key)) {
			options.pluto.*int_field = get_int(uuid, key, val);
		} else if (key == "codegen_context") {
			options.pluto.parameter_lower_bound = get_bool(uuid, key, val) ? 1 : 0;
		} else if (key == "fuse") {
			const std::string fuse = get_enum(uuid, key, val, {"none", "maximal", "smart", "typed", "hybrid"});
			if (fuse == "none") {
				options.pluto.fuse = pesto::PlutoWrapper::FusePolicy::kNone;
			} else if (fuse == "maximal") {
				options.pluto.fuse = pesto::PlutoWrapper::FusePolicy::kMaximal;
			} else if (fuse == "smart") {
				options.pluto.fuse = pesto::PlutoWrapper::FusePolicy::kSmart;
			} else if (fuse == "typed") {
				options.pluto.fuse = pesto::PlutoWrapper::FusePolicy::kTyped;
			} else {
				options.pluto.fuse = pesto::PlutoWrapper::FusePolicy::kHybrid;
			}
		} else if (key == "tile-sizes") {
			if (!val.is_array() ||
				!std::all_of(val.begin(), val.end(), [](const Json &v) { return v.is_number_integer(); })) {
				config_error(uuid, "option 'tile-sizes' must be an array of integers");
			}
			val.get_to(options.pluto.tile_sizes);
		} else if (key == "out_file" || key == "readscop" || key == "pet") {
			logger_->warn("Option '{}' is not handled by PlutoPassBuilder", key);
		} else if (key == "cloogf" || key == "cloogl" || key == "cloogsh" || key == "cloogbacktrack") {
			logger_->warn("Cloog options are not handled by PlutoPassBuilder as Pluto does not directly generate code");
		} else {
			config_error(uuid, "unknown Pluto option '" + key + "'");
		}
	}

	try {
		return std::make_unique<PlutoPass>(std::move(options));
	} catch (const std::invalid_argument &e) {
		config_error(uuid, e.what());
	}
}
