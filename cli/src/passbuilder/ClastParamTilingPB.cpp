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
	logger = log::get_logger("pb/param-tiling");
}

ClastParamTilingPB::~ClastParamTilingPB() {}

std::unique_ptr<pesto::pass::IPass> ClastParamTilingPB::build(PassManagerBuilder &builder, const json &j) {
	using pesto::pass::ParamTilingPass;

	(void)builder;

	std::unique_ptr<ParamTilingPass> pass = std::make_unique<ParamTilingPass>();

	const std::string &uuid = getID();
	checkKeys(uuid, j,
			  {"gen-trahrhe", "trahrhe-use-dichotomy", "bound-compute-method", "types", "boundCorrectionStrategy",
			   "volumeCheck", "clast", "skewed-tiles"});
	for (auto &[key, val] : j.items()) {
		if (key == "uuid") {
			continue;
		}
		if (key == "gen-trahrhe") {
			pass->gen_trahrhe = getBool(uuid, key, val);
			continue;
		}
		if (key == "trahrhe-use-dichotomy") {
			pass->trahrhe_use_dichotomy = getBool(uuid, key, val);
			continue;
		}
		if (key == "bound-compute-method") {
			std::string valStr = getEnum(uuid, key, val, {"fill-last", "default", "fill-first"});
			if (valStr == "fill-first") {
				pass->setBoundComputeMethod(pass::BoundComputeMethod::FILL_FIRST);
			} else {
				pass->setBoundComputeMethod(pass::BoundComputeMethod::FILL_LAST);
			}
			continue;
		}
		if (key == "types") {
			if (!val.is_array()) {
				configError(uuid, "option 'types' must be an array of strings");
			}
			bool warnedScheduled = false;
			for (const auto &eltJson : val) {
				std::string elt =
					getEnum(uuid, "types", eltJson, {"algebraic", "rectangular", "scheduled", "last-dim-rect"});
				pass::ParamTilingType type;
				if (elt == "algebraic") {
					type = pass::ParamTilingType::ALGEBRAIC;
				} else if (elt == "rectangular") {
					type = pass::ParamTilingType::RECTANGULAR;
				} else if (elt == "scheduled") {
					type = pass::ParamTilingType::SCHEDULED;
					if (!warnedScheduled) {
						logger->warn("Tiling type 'scheduled' is EXPERIMENTAL, barely tested, and not expected to be "
									 "faster. Prefer isl-tpz-tiling.");
						warnedScheduled = true;
					}
				} else {
					type = pass::ParamTilingType::LAST_DIM_RECT;
				}
				pass->pushTilingType(type);
			}
			continue;
		}
		if (key == "skewed-tiles") {
			std::string valStr = getEnum(uuid, key, val, {"error", "scheduled"});
			pass->setSkewedTilesPolicy(valStr == "scheduled" ? pass::SkewedTilesPolicy::SCHEDULED
															 : pass::SkewedTilesPolicy::ERROR);
			continue;
		}
		if (key == "boundCorrectionStrategy") {
			std::string valStr =
				getEnum(uuid, key, val, {"no-correction", "correct", "shout-and-continue", "shout-and-die"});
			if (valStr == "no-correction") {
				pass->setBoundCorrectionStrategy(pass::BoundCorrectionStrategy::NO_CORRECTION);
			} else if (valStr == "correct") {
				pass->setBoundCorrectionStrategy(pass::BoundCorrectionStrategy::CORRECT);
			} else if (valStr == "shout-and-continue") {
				pass->setBoundCorrectionStrategy(pass::BoundCorrectionStrategy::SHOUT_AND_CONTINUE);
			} else {
				pass->setBoundCorrectionStrategy(pass::BoundCorrectionStrategy::SHOUT_AND_DIE);
			}
			continue;
		}
		if (key == "volumeCheck") {
			if (!val.is_object()) {
				configError(uuid, "option 'volumeCheck' must be a JSON object");
			}
			for (auto &[k, v] : val.items()) {
				if (k == "strategy") {
					std::string vStr = getEnum(uuid, "volumeCheck.strategy", v,
											   {"no-check", "check-and-die", "check-and-warn",
												"no-tile-until-threshold", "dynamic-tile-until-threshold"});
					if (vStr == "no-check") {
						pass->setVolumeCheckStrategy(pass::VolumeCheckStrategy::NO_CHECK);
					} else if (vStr == "check-and-die") {
						pass->setVolumeCheckStrategy(pass::VolumeCheckStrategy::CHECK_AND_DIE);
					} else if (vStr == "check-and-warn") {
						pass->setVolumeCheckStrategy(pass::VolumeCheckStrategy::CHECK_AND_WARN);
					} else if (vStr == "no-tile-until-threshold") {
						pass->setVolumeCheckStrategy(pass::VolumeCheckStrategy::NO_TILE_UNTIL_THRESHOLD);
					} else {
						pass->setVolumeCheckStrategy(pass::VolumeCheckStrategy::DYNAMIC_TILE_UNTIL_THRESHOLD);
					}
				} else if (k == "trigger") {
					std::string vStr =
						getEnum(uuid, "volumeCheck.trigger", v, {"never", "always", "first-outer-iterator-dependency"});
					if (vStr == "never") {
						pass->setVolumeCheckTrigger(pass::VolumeCheckTrigger::NEVER);
					} else if (vStr == "always") {
						pass->setVolumeCheckTrigger(pass::VolumeCheckTrigger::ALWAYS);
					} else {
						pass->setVolumeCheckTrigger(pass::VolumeCheckTrigger::FIRST_OUTER_ITERATOR_DEPENDENCY);
					}
				} else if (k == "threshold") {
					pass->setVolumeCheckThreshold(getString(uuid, "volumeCheck.threshold", v));
				} else {
					configError(uuid, "unknown option 'volumeCheck." + k +
										  "' (expected 'strategy', 'trigger' or 'threshold')");
				}
			}
			continue;
		}
		if (key == "clast") {
			if (!val.is_object()) {
				configError(uuid, "option 'clast' must be a JSON object");
			}
			auto clastPB = builder.getPassBuilder(GenClastPB::getID());
			if (!clastPB.has_value()) {
				logger->error("GenClastPB pass builder not found. 'clast' attribute require GenClastPass to be "
							  "generated. Make sure to register the correct builder ");
				throw std::runtime_error("'" + GenClastPB::getID() + "' pass builder not found");
			}
			// Apply on the preset pass so defaults not given in 'clast' are kept.
			static_cast<GenClastPB &>(clastPB->get()).configure(pass->getGenClastPass(), val);
			continue;
		}
	}

	return pass;
}
