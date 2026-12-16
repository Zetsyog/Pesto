/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "pipeline/ParamTilingPB.hpp"
#include "pipeline/GenClastPB.hpp"
#include "pipeline/PassManagerBuilder.hpp"
#include <pesto/pass/ParamTilingPass.hpp>

using namespace pesto::pipeline;

ParamTilingPB::ParamTilingPB() {
	logger_ = log::get_logger("pb/param-tiling");
}

ParamTilingPB::~ParamTilingPB() {}

std::unique_ptr<pesto::pass::IPass> ParamTilingPB::build(PassManagerBuilder &builder, const Json &j) {
	using pesto::pass::ParamTilingPass;

	ParamTilingPass::Options options;

	const std::string &uuid = get_id();
	check_keys(uuid, j,
			   {"gen-trahrhe", "trahrhe-use-dichotomy", "bound-compute-method", "types", "boundCorrectionStrategy",
				"volumeCheck", "clast", "skewed-tiles"});
	for (auto &[key, val] : j.items()) {
		if (key == "uuid") {
			continue;
		}
		if (key == "gen-trahrhe") {
			options.should_gen_trahrhe = get_bool(uuid, key, val);
			continue;
		}
		if (key == "trahrhe-use-dichotomy") {
			options.should_use_trahrhe_dichotomy = get_bool(uuid, key, val);
			continue;
		}
		if (key == "bound-compute-method") {
			std::string val_str = get_enum(uuid, key, val, {"fill-last", "default", "fill-first"});
			if (val_str == "fill-first") {
				options.bound_compute_method = ParamTilingPass::BoundComputeMethod::kFillFirst;
			} else {
				options.bound_compute_method = ParamTilingPass::BoundComputeMethod::kFillLast;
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
				ParamTilingPass::TilingType type;
				if (elt == "algebraic") {
					type = ParamTilingPass::TilingType::kAlgebraic;
				} else if (elt == "rectangular") {
					type = ParamTilingPass::TilingType::kRectangular;
				} else if (elt == "scheduled") {
					type = ParamTilingPass::TilingType::kScheduled;
					if (!has_warned_scheduled) {
						logger_->warn("Tiling type 'scheduled' is EXPERIMENTAL, barely tested, and not expected to be "
									  "faster. Prefer isl-tpz-tiling.");
						has_warned_scheduled = true;
					}
				} else {
					type = ParamTilingPass::TilingType::kLastDimRect;
				}
				options.tiling_types.push_back(type);
			}
			continue;
		}
		if (key == "skewed-tiles") {
			std::string val_str = get_enum(uuid, key, val, {"error", "scheduled"});
			options.skewed_tiles_policy = val_str == "scheduled" ? ParamTilingPass::SkewedTilesPolicy::kScheduled
																 : ParamTilingPass::SkewedTilesPolicy::kError;
			continue;
		}
		if (key == "boundCorrectionStrategy") {
			std::string val_str =
				get_enum(uuid, key, val, {"no-correction", "correct", "shout-and-continue", "shout-and-die"});
			if (val_str == "no-correction") {
				options.bound_correction_strategy = ParamTilingPass::BoundCorrectionStrategy::kNoCorrection;
			} else if (val_str == "correct") {
				options.bound_correction_strategy = ParamTilingPass::BoundCorrectionStrategy::kCorrect;
			} else if (val_str == "shout-and-continue") {
				options.bound_correction_strategy = ParamTilingPass::BoundCorrectionStrategy::kShoutAndContinue;
			} else {
				options.bound_correction_strategy = ParamTilingPass::BoundCorrectionStrategy::kShoutAndDie;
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
						options.volume_check_strategy = ParamTilingPass::VolumeCheckStrategy::kNoCheck;
					} else if (v_str == "check-and-die") {
						options.volume_check_strategy = ParamTilingPass::VolumeCheckStrategy::kCheckAndDie;
					} else if (v_str == "check-and-warn") {
						options.volume_check_strategy = ParamTilingPass::VolumeCheckStrategy::kCheckAndWarn;
					} else if (v_str == "no-tile-until-threshold") {
						options.volume_check_strategy = ParamTilingPass::VolumeCheckStrategy::kNoTileUntilThreshold;
					} else {
						options.volume_check_strategy =
							ParamTilingPass::VolumeCheckStrategy::kDynamicTileUntilThreshold;
					}
				} else if (k == "trigger") {
					std::string v_str = get_enum(uuid, "volumeCheck.trigger", v,
												 {"never", "always", "first-outer-iterator-dependency"});
					if (v_str == "never") {
						options.volume_check_trigger = ParamTilingPass::VolumeCheckTrigger::kNever;
					} else if (v_str == "always") {
						options.volume_check_trigger = ParamTilingPass::VolumeCheckTrigger::kAlways;
					} else {
						options.volume_check_trigger =
							ParamTilingPass::VolumeCheckTrigger::kFirstOuterIteratorDependency;
					}
				} else if (k == "threshold") {
					options.volume_check_threshold = get_string(uuid, "volumeCheck.threshold", v);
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
			// Apply on the preset options so defaults not given in 'clast' are kept.
			static_cast<GenClastPB &>(clast_pb->get()).configure(options.gen_clast, val);
			continue;
		}
	}

	return std::make_unique<ParamTilingPass>(std::move(options));
}
