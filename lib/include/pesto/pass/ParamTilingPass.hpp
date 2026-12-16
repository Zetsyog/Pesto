/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <optional>
#include <set>
#include <string>
#include <vector>

#include <pesto/pass/GenClastPass.hpp>
#include <pesto/pass/Pass.hpp>

namespace pesto {

namespace pass {

/**
 * Parametric tiling of the clast (`param-tiling`): tile sizes are the DIV0, DIV1, ... macros of the
 * generated code. See doc/passes/ParamTilingPass.md.
 */
class ParamTilingPass : public IPass {
  public:
	/** How a tiled level is tiled ("types"). */
	enum class TilingType { kRectangular, kAlgebraic, kScheduled, kLastDimRect };

	/** What the pass does when Pluto skewed the tile loops ("skewed-tiles"). */
	enum class SkewedTilesPolicy {
		kError,		/**< reject the scop (default) */
		kScheduled, /**< experimental run-time scheduled tiling of the two outermost tiled levels */
	};

	/** "volumeCheck.trigger". */
	enum class VolumeCheckTrigger {
		kNever,
		kAlways,
		kFirstOuterIteratorDependency,
	};

	/** "bound-compute-method". */
	enum class BoundComputeMethod {
		kFillLast,
		kFillFirst,
	};

	/** "boundCorrectionStrategy". */
	enum class BoundCorrectionStrategy {
		kNoCorrection,
		kShoutAndDie,
		kShoutAndContinue,
		kCorrect,
	};

	/** "volumeCheck.strategy". */
	enum class VolumeCheckStrategy {
		kNoCheck,
		kCheckAndWarn,
		kCheckAndDie,
		kNoTileUntilThreshold,
		kDynamicTileUntilThreshold,
	};

	/** One field per JSON key of doc/passes/ParamTilingPass.md. */
	struct Options {
		/** "gen-trahrhe": write the trahrhe headers of the algebraic tiles. */
		bool should_gen_trahrhe = false;
		/** "trahrhe-use-dichotomy". */
		bool should_use_trahrhe_dichotomy = true;
		/** "bound-compute-method". */
		BoundComputeMethod bound_compute_method = BoundComputeMethod::kFillLast;
		/** "types": one per tiled level, the last one for the deeper levels. Empty: algebraic. */
		std::vector<TilingType> tiling_types;
		/** "boundCorrectionStrategy". */
		BoundCorrectionStrategy bound_correction_strategy = BoundCorrectionStrategy::kNoCorrection;
		/** "volumeCheck.strategy". */
		VolumeCheckStrategy volume_check_strategy = VolumeCheckStrategy::kDynamicTileUntilThreshold;
		/** "volumeCheck.trigger". */
		VolumeCheckTrigger volume_check_trigger = VolumeCheckTrigger::kFirstOuterIteratorDependency;
		/** "volumeCheck.threshold". */
		std::optional<std::string> volume_check_threshold;
		/** "skewed-tiles". */
		SkewedTilesPolicy skewed_tiles_policy = SkewedTilesPolicy::kError;
		/** "clast": clast generation before tiling. */
		GenClastPass::Options gen_clast = GenClastPass::Options::for_tiling();
	};

	ParamTilingPass();
	explicit ParamTilingPass(Options options);
	~ParamTilingPass() override;

	const Options &options() const {
		return options_;
	}

	Bundle apply(Bundle &&bundle) override;
	std::set<std::string_view> input_irs() const override;
	std::optional<std::string_view> output_ir() const override;

  private:
	Options options_;
};

} // namespace pass

} // namespace pesto
