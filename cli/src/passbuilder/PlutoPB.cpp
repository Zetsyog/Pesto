/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "passbuilder/PlutoPB.hpp"
#include <pesto/pass/PlutoPass.hpp>

using namespace pesto::builder;

#define PESTO_BIND_PLUTO_INTOPT(json_key, json_val, pluto_opt, name)                                                   \
	if (json_key == #name) {                                                                                           \
		if (!json_val.is_number_integer()) {                                                                           \
			config_error(get_id(), "option '" + std::string(json_key) + "' must be an integer");                       \
		}                                                                                                              \
		pluto_opt.name = json_val;                                                                                     \
		continue;                                                                                                      \
	}
#define PESTO_BIND_PLUTO_BOOLOPT(json_key, json_val, pluto_opt, name)                                                  \
	if (json_key == #name) {                                                                                           \
		if (!json_val.is_boolean()) {                                                                                  \
			config_error(get_id(), "option '" + std::string(json_key) + "' must be a boolean");                        \
		}                                                                                                              \
		pluto_opt.name = json_val;                                                                                     \
		continue;                                                                                                      \
	}

PlutoPB::PlutoPB() {
	logger_ = log::get_logger("pb/pluto");
}

PlutoPB::~PlutoPB() {}

std::unique_ptr<pesto::pass::IPass> PlutoPB::build(PassManagerBuilder &builder, const Json &j) {
	(void)builder;

	const std::string &uuid = get_id();
	check_keys(uuid, j, {"options"});
	if (!j.contains("options")) {
		return std::make_unique<pesto::pass::PlutoPass>();
	}

	auto options = j["options"];
	if (!options.is_object()) {
		config_error(uuid, "'options' must be a JSON object");
	}

	// pesto's own option first; the others are Pluto's, set on the pass's PlutoWrapper.
	pesto::pass::PlutoPass::Options pass_options;
	if (options.contains("check_legality")) {
		pass_options.should_check_legality = get_bool(uuid, "check_legality", options["check_legality"]);
	}
	auto pass = std::make_unique<pesto::pass::PlutoPass>(pass_options);

	// special iterator member functions for objects
	for (auto &[key, val] : options.items()) {
		if (key == "check_legality") {
			continue;
		}
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), tile);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), intratileopt);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), diamondtile);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), per_cc_obj);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), dynschedule);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), dynschedule_graph_old);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), dyn_trans_deps_tasks);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), fulldiamondtile);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), parallel);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), innerpar);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), unrolljam);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), prevector);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), rar);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), delayed_cut);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), hybridcut);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), codegen_context);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), scancount);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), forceparallel);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), multipar);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), second_level_tile);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), find_tile_sizes);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), identity);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), bee);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), isldep);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), candldep);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), isldepaccesswise);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), isldepcoalesce);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), lastwriter);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), nodepbound);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), scalpriv);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), pipsolve);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), islsolve);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), glpk);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), gurobi);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), lp);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), dfp);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), ilp);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), lpcolour);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), scc_cluster);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), iss);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->pluto().get_options(), flic);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->pluto().get_options(), ft);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->pluto().get_options(), lt);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->pluto().get_options(), ufactor);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->pluto().get_options(), coeff_bound);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->pluto().get_options(), cache_size);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->pluto().get_options(), data_element_size);

		if (key == "fuse") {
			std::string fuse = get_enum(uuid, key, val, {"none", "maximal", "smart", "typed", "hybrid"});
			if (fuse == "none") {
				pass->pluto().get_options().fuse = kNoFuse;
			} else if (fuse == "maximal") {
				pass->pluto().get_options().fuse = kMaximalFuse;
			} else if (fuse == "smart") {
				pass->pluto().get_options().fuse = kSmartFuse;
			} else if (fuse == "typed") {
				pass->pluto().get_options().fuse = kTypedFuse;
			} else {
				pass->pluto().get_options().fuse = kHybridFuse;
			}
			continue;
		}
		if (key == "tile-sizes") {
			if (!val.is_array() ||
				!std::all_of(val.begin(), val.end(), [](const Json &v) { return v.is_number_integer(); })) {
				config_error(uuid, "option 'tile-sizes' must be an array of integers");
			}
			std::vector<int> tile_sizes;
			val.get_to(tile_sizes);
			pass->pluto().set_tile_sizes(tile_sizes);
			continue;
		}
		// warnings for unhandled options
		if (key == "out_file") {
			logger_->warn("Option 'out_file' is not handled by PlutoPassBuilder");
			continue;
		}

		if (key == "cloogf" || key == "cloogl" || key == "cloogsh" || key == "cloogbacktrack") {
			logger_->warn("Cloog options are not handled by PlutoPassBuilder as Pluto does not directly generate code");
			continue;
		}
		if (key == "silent") {
			bool is_b = get_bool(uuid, key, val);
			pass->pluto().get_options().silent = is_b;
			pass->pluto().get_options().quiet = is_b;
			continue;
		}
		if (key == "debug") {
			bool is_b = get_bool(uuid, key, val);
			pass->pluto().get_options().debug = is_b;
			pass->pluto().get_options().moredebug = is_b;
			continue;
		}
		if (key == "readscop") {
			logger_->warn("Option 'readscop' is not handled by PlutoPassBuilder");
			continue;
		}
		if (key == "pet") {
			logger_->warn("Option 'pet' is not handled by PlutoPassBuilder");
			continue;
		}
		config_error(uuid, "unknown Pluto option '" + key + "'");
	}

	return pass;
}
