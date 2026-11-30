/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/pass/Pluto.hpp>
#include <pesto/passbuilder/PlutoPB.hpp>

using namespace pesto::builder;

#define PESTO_BIND_PLUTO_INTOPT(json_key, json_val, pluto_opt, name)                                                   \
	if (json_key == #name) {                                                                                           \
		if (!json_val.is_number_integer()) {                                                                           \
			configError(getID(), "option '" + std::string(json_key) + "' must be an integer");                         \
		}                                                                                                              \
		pluto_opt.name = json_val;                                                                                     \
		continue;                                                                                                      \
	}
#define PESTO_BIND_PLUTO_BOOLOPT(json_key, json_val, pluto_opt, name)                                                  \
	if (json_key == #name) {                                                                                           \
		if (!json_val.is_boolean()) {                                                                                  \
			configError(getID(), "option '" + std::string(json_key) + "' must be a boolean");                          \
		}                                                                                                              \
		pluto_opt.name = json_val;                                                                                     \
		continue;                                                                                                      \
	}

PlutoPB::PlutoPB() {
	logger = log::get_logger("pb/pluto");
}

PlutoPB::~PlutoPB() {}

std::unique_ptr<pesto::pass::IPass> PlutoPB::build(PassManagerBuilder &builder, const json &j) {
	(void)builder;

	const std::string &uuid = getID();
	checkKeys(uuid, j, {"options"});
	auto pass = std::make_unique<pesto::pass::PlutoPass>();
	if (!j.contains("options")) {
		return pass;
	}

	auto options = j["options"];
	if (!options.is_object()) {
		configError(uuid, "'options' must be a JSON object");
	}

	// special iterator member functions for objects
	for (auto &[key, val] : options.items()) {
		if (key == "check_legality") {
			pass->setCheckLegality(getBool(uuid, key, val));
			continue;
		}
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), tile);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), intratileopt);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), diamondtile);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), per_cc_obj);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), dynschedule);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), dynschedule_graph_old);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), dyn_trans_deps_tasks);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), fulldiamondtile);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), parallel);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), innerpar);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), unrolljam);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), prevector);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), rar);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), delayed_cut);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), hybridcut);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), codegen_context);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), scancount);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), forceparallel);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), multipar);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), second_level_tile);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), find_tile_sizes);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), identity);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), bee);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), isldep);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), candldep);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), isldepaccesswise);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), isldepcoalesce);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), lastwriter);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), nodepbound);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), scalpriv);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), pipsolve);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), islsolve);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), glpk);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), gurobi);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), lp);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), dfp);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), ilp);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), lpcolour);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), scc_cluster);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), iss);
		PESTO_BIND_PLUTO_BOOLOPT(key, val, pass->getPluto().getOptions(), flic);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->getPluto().getOptions(), ft);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->getPluto().getOptions(), lt);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->getPluto().getOptions(), ufactor);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->getPluto().getOptions(), coeff_bound);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->getPluto().getOptions(), cache_size);
		PESTO_BIND_PLUTO_INTOPT(key, val, pass->getPluto().getOptions(), data_element_size);

		if (key == "fuse") {
			std::string fuse = getEnum(uuid, key, val, {"none", "maximal", "smart", "typed", "hybrid"});
			if (fuse == "none") {
				pass->getPluto().getOptions().fuse = kNoFuse;
			} else if (fuse == "maximal") {
				pass->getPluto().getOptions().fuse = kMaximalFuse;
			} else if (fuse == "smart") {
				pass->getPluto().getOptions().fuse = kSmartFuse;
			} else if (fuse == "typed") {
				pass->getPluto().getOptions().fuse = kTypedFuse;
			} else {
				pass->getPluto().getOptions().fuse = kHybridFuse;
			}
			continue;
		}
		if (key == "tile-sizes") {
			if (!val.is_array() ||
				!std::all_of(val.begin(), val.end(), [](const json &v) { return v.is_number_integer(); })) {
				configError(uuid, "option 'tile-sizes' must be an array of integers");
			}
			std::vector<int> tile_sizes;
			val.get_to(tile_sizes);
			pass->getPluto().setTileSizes(tile_sizes);
			continue;
		}
		// warnings for unhandled options
		if (key == "out_file") {
			logger->warn("Option 'out_file' is not handled by PlutoPassBuilder");
			continue;
		}

		if (key == "cloogf" || key == "cloogl" || key == "cloogsh" || key == "cloogbacktrack") {
			logger->warn("Cloog options are not handled by PlutoPassBuilder as Pluto does not directly generate code");
			continue;
		}
		if (key == "silent") {
			bool b = getBool(uuid, key, val);
			pass->getPluto().getOptions().silent = b;
			pass->getPluto().getOptions().quiet = b;
			continue;
		}
		if (key == "debug") {
			bool b = getBool(uuid, key, val);
			pass->getPluto().getOptions().debug = b;
			pass->getPluto().getOptions().moredebug = b;
			continue;
		}
		if (key == "readscop") {
			logger->warn("Option 'readscop' is not handled by PlutoPassBuilder");
			continue;
		}
		if (key == "pet") {
			logger->warn("Option 'pet' is not handled by PlutoPassBuilder");
			continue;
		}
		configError(uuid, "unknown Pluto option '" + key + "'");
	}

	return pass;
}
