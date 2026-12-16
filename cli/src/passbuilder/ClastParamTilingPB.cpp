/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "passbuilder/ClastParamTilingPB.hpp"
#include "passbuilder/GenClastPB.hpp"
#include <pesto/pass/ParamTilingPass.hpp>

using namespace pesto::builder;

ClastParamTilingPB::ClastParamTilingPB() {
	logger_ = log::get_logger("pb/param-tiling");
}

ClastParamTilingPB::~ClastParamTilingPB() {}

std::unique_ptr<pesto::pass::IPass> ClastParamTilingPB::build(PassManagerBuilder &builder, const Json &j) {
	using pesto::pass::ParamTilingPass;

	(void)builder;

	std::unique_ptr<ParamTilingPass> pass = std::make_unique<ParamTilingPass>();

	const std::string &uuid = get_id();
	check_keys(uuid, j,
			   {"gen-trahrhe", "trahrhe-use-dichotomy", "bound-compute-method", "types", "boundCorrectionStrategy",
				"volumeCheck", "clast", "skewed-tiles"});
	for (auto &[key, val] : j.items()) {
		if (key == "uuid") {
			continue;
		}
		if (key == "gen-trahrhe") {
			pass->should_gen_trahrhe = get_bool(uuid, key, val);
			continue;
		}
		if (key == "trahrhe-use-dichotomy") {
			pass->should_use_trahrhe_dichotomy = get_bool(uuid, key, val);
			continue;
		}
		if (key == "bound-compute-method") {
			std::string val_str = get_enum(uuid, key, val, {"fill-last", "default", "fill-first"});
			if (val_str == "fill-first") {
				pass->set_bound_compute_method(pass::BoundComputeMethod::kFillFirst);
			} else {
				pass->set_bound_compute_method(pass::BoundComputeMethod::kFillLast);
			}
			continue;
		}
		if (key == "types") {
			if (!val.is_array()) {
				config_error(uuid, "option 'types' must be an array of strings");
			}
			bool has_warned_scheduled = false;
			for (const auto &elt_json : val) {
				std::string elt =
					get_enum(uuid, "types", elt_json, {"algebraic", "rectangular", "scheduled", "last-dim-rect"});
				pass::ParamTilingType type;
				if (elt == "algebraic") {
					type = pass::ParamTilingType::kAlgebraic;
				} else if (elt == "rectangular") {
					type = pass::ParamTilingType::kRectangular;
				} else if (elt == "scheduled") {
					type = pass::ParamTilingType::kScheduled;
					if (!has_warned_scheduled) {
						logger_->warn("Tiling type 'scheduled' is EXPERIMENTAL, barely tested, and not expected to be "
									  "faster. Prefer isl-tpz-tiling.");
						has_warned_scheduled = true;
					}
				} else {
					type = pass::ParamTilingType::kLastDimRect;
				}
				pass->push_tiling_type(type);
			}
			continue;
		}
		if (key == "skewed-tiles") {
			std::string val_str = get_enum(uuid, key, val, {"error", "scheduled"});
			pass->set_skewed_tiles_policy(val_str == "scheduled" ? pass::SkewedTilesPolicy::kScheduled
																 : pass::SkewedTilesPolicy::kError);
			continue;
		}
		if (key == "boundCorrectionStrategy") {
			std::string val_str =
				get_enum(uuid, key, val, {"no-correction", "correct", "shout-and-continue", "shout-and-die"});
			if (val_str == "no-correction") {
				pass->set_bound_correction_strategy(pass::BoundCorrectionStrategy::kNoCorrection);
			} else if (val_str == "correct") {
				pass->set_bound_correction_strategy(pass::BoundCorrectionStrategy::kCorrect);
			} else if (val_str == "shout-and-continue") {
				pass->set_bound_correction_strategy(pass::BoundCorrectionStrategy::kShoutAndContinue);
			} else {
				pass->set_bound_correction_strategy(pass::BoundCorrectionStrategy::kShoutAndDie);
			}
			continue;
		}
		if (key == "volumeCheck") {
			if (!val.is_object()) {
				config_error(uuid, "option 'volumeCheck' must be a JSON object");
			}
			for (auto &[k, v] : val.items()) {
				if (k == "strategy") {
					std::string v_str = get_enum(uuid, "volumeCheck.strategy", v,
												 {"no-check", "check-and-die", "check-and-warn",
												  "no-tile-until-threshold", "dynamic-tile-until-threshold"});
					if (v_str == "no-check") {
						pass->set_volume_check_strategy(pass::VolumeCheckStrategy::kNoCheck);
					} else if (v_str == "check-and-die") {
						pass->set_volume_check_strategy(pass::VolumeCheckStrategy::kCheckAndDie);
					} else if (v_str == "check-and-warn") {
						pass->set_volume_check_strategy(pass::VolumeCheckStrategy::kCheckAndWarn);
					} else if (v_str == "no-tile-until-threshold") {
						pass->set_volume_check_strategy(pass::VolumeCheckStrategy::kNoTileUntilThreshold);
					} else {
						pass->set_volume_check_strategy(pass::VolumeCheckStrategy::kDynamicTileUntilThreshold);
					}
				} else if (k == "trigger") {
					std::string v_str = get_enum(uuid, "volumeCheck.trigger", v,
												 {"never", "always", "first-outer-iterator-dependency"});
					if (v_str == "never") {
						pass->set_volume_check_trigger(pass::VolumeCheckTrigger::kNever);
					} else if (v_str == "always") {
						pass->set_volume_check_trigger(pass::VolumeCheckTrigger::kAlways);
					} else {
						pass->set_volume_check_trigger(pass::VolumeCheckTrigger::kFirstOuterIteratorDependency);
					}
				} else if (k == "threshold") {
					pass->set_volume_check_threshold(get_string(uuid, "volumeCheck.threshold", v));
				} else {
					config_error(uuid, "unknown option 'volumeCheck." + k +
										   "' (expected 'strategy', 'trigger' or 'threshold')");
				}
			}
			continue;
		}
		if (key == "clast") {
			if (!val.is_object()) {
				config_error(uuid, "option 'clast' must be a JSON object");
			}
			auto clast_pb = builder.get_pass_builder(GenClastPB::get_id());
			if (!clast_pb.has_value()) {
				logger_->error("GenClastPB pass builder not found. 'clast' attribute require GenClastPass to be "
							   "generated. Make sure to register the correct builder ");
				throw std::runtime_error("'" + GenClastPB::get_id() + "' pass builder not found");
			}
			// Apply on the preset pass so defaults not given in 'clast' are kept.
			static_cast<GenClastPB &>(clast_pb->get()).configure(pass->get_gen_clast_pass(), val);
			continue;
		}
	}

	return pass;
}
