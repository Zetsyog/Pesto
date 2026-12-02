/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/pass/clast/ParamTiling.hpp>
#include <pesto/passbuilder/ClastParamTilingPB.hpp>
#include <pesto/passbuilder/GenClastPB.hpp>

using namespace pesto::builder;

ClastParamTilingPB::ClastParamTilingPB() {
	logger = log::get_logger("pb/param-tiling");
}

ClastParamTilingPB::~ClastParamTilingPB() {}

std::unique_ptr<pesto::pass::IPass> ClastParamTilingPB::build(PassManagerBuilder &builder, const json &j) {
	using pesto::pass::ClastParamTilingPass;

	(void)builder;

	std::unique_ptr<ClastParamTilingPass> pass = std::make_unique<ClastParamTilingPass>();

	const std::string &uuid = getID();
	checkKeys(uuid, j,
			  {"gen-trahrhe", "trahrhe-mask", "trahrhe-use-dichotomy", "bound-compute-method", "types", "pluto",
			   "boundCorrectionStrategy", "volumeCheck", "clast", "skewed-tiles"});
	for (auto &[key, val] : j.items()) {
		if (key == "uuid") {
			continue;
		}
		if (key == "gen-trahrhe") {
			pass->gen_trahrhe = getBool(uuid, key, val);
			continue;
		}
		if (key == "trahrhe-mask") {
			logger->warn("Trahrhe-mask is deprecated. Use "
						 "trahrhe-use-dichotomy"
						 "attribute instead.");
			continue;
		}
		if (key == "trahrhe-use-dichotomy") {
			pass->trahrhe_use_dichotomy = getBool(uuid, key, val);
			continue;
		}
		if (key == "bound-compute-method") {
			std::string valStr = getEnum(uuid, key, val, {"fill-last", "default", "fill-first"});
			if (valStr == "fill-first") {
				pass->setBoundComputeMethod(ptile::codegen::BoundComputeMethod::FILL_FIRST);
			} else {
				pass->setBoundComputeMethod(ptile::codegen::BoundComputeMethod::FILL_LAST);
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
				ParamTilingType type;
				if (elt == "algebraic") {
					type = ParamTilingType::ALGEBRAIC;
				} else if (elt == "rectangular") {
					type = ParamTilingType::RECTANGULAR;
				} else if (elt == "scheduled") {
					type = ParamTilingType::SCHEDULED;
					if (!warnedScheduled) {
						logger->warn("Tiling type 'scheduled' is EXPERIMENTAL, barely tested, and not expected to be "
									 "faster. Prefer isl-tpz-tiling.");
						warnedScheduled = true;
					}
				} else {
					type = ParamTilingType::LAST_DIM_RECT;
				}
				pass->pushTilingType(type);
			}
			continue;
		}
		if (key == "skewed-tiles") {
			std::string valStr = getEnum(uuid, key, val, {"error", "scheduled"});
			pass->setSkewedTilesPolicy(valStr == "scheduled" ? SkewedTilesPolicy::SCHEDULED : SkewedTilesPolicy::ERROR);
			continue;
		}
		if (key == "pluto") {
			logger->warn("Pluto pass is deprecated. You should call a pluto "
						 "pass before the param-tiling pass instead.");
			continue;
		}
		if (key == "boundCorrectionStrategy") {
			std::string valStr =
				getEnum(uuid, key, val, {"no-correction", "correct", "shout-and-continue", "shout-and-die"});
			if (valStr == "no-correction") {
				pass->setBoundCorrectionStrategy(ptile::codegen::BoundCorrectionStrategy::NO_CORRECTION);
			} else if (valStr == "correct") {
				pass->setBoundCorrectionStrategy(ptile::codegen::BoundCorrectionStrategy::CORRECT);
			} else if (valStr == "shout-and-continue") {
				pass->setBoundCorrectionStrategy(ptile::codegen::BoundCorrectionStrategy::SHOUT_AND_CONTINUE);
			} else {
				pass->setBoundCorrectionStrategy(ptile::codegen::BoundCorrectionStrategy::SHOUT_AND_DIE);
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
											   {"no-check", "check-and-die", "check-and-warn", "no-tile-until-threshold",
												"dynamic-tile-until-threshold"});
					if (vStr == "no-check") {
						pass->setVolumeCheckStrategy(ptile::codegen::VolumeCheckStrategy::NO_CHECK);
					} else if (vStr == "check-and-die") {
						pass->setVolumeCheckStrategy(ptile::codegen::VolumeCheckStrategy::CHECK_AND_DIE);
					} else if (vStr == "check-and-warn") {
						pass->setVolumeCheckStrategy(ptile::codegen::VolumeCheckStrategy::CHECK_AND_WARN);
					} else if (vStr == "no-tile-until-threshold") {
						pass->setVolumeCheckStrategy(ptile::codegen::VolumeCheckStrategy::NO_TILE_UNTIL_THRESHOLD);
					} else {
						pass->setVolumeCheckStrategy(ptile::codegen::VolumeCheckStrategy::DYNAMIC_TILE_UNTIL_THRESHOLD);
					}
				} else if (k == "trigger") {
					std::string vStr =
						getEnum(uuid, "volumeCheck.trigger", v, {"never", "always", "first-outer-iterator-dependency"});
					if (vStr == "never") {
						pass->setVolumeCheckTrigger(VolumeCheckTrigger::NEVER);
					} else if (vStr == "always") {
						pass->setVolumeCheckTrigger(VolumeCheckTrigger::ALWAYS);
					} else {
						pass->setVolumeCheckTrigger(VolumeCheckTrigger::FIRST_OUTER_ITERATOR_DEPENDENCY);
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
