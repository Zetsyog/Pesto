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

#include <pesto/ir/ClastIR.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/GenClastPass.hpp>
#include <pesto/pass/Pass.hpp>

namespace pesto::pass {

class TpzTilingPass : public IPass {
  public:
	/**
	 * How the inner domain bounds the reduction dimension.
	 * kTight: intersect with the deepest statements' domain (best balance, but
	 *         drops outer points where the reduction is empty: wrong on cholesky).
	 * kAuto:  tight when the reduction covers the outer domain, wide otherwise.
	 * kWide:  always 0 <= t_red <= t_outer.
	 */
	enum class ReductionExtent { kTight, kAuto, kWide };

	/**
	 * Where max_cut_volume() comes from.
	 * kScript:  the generated code includes "maxcut.h", to build with
	 *           utilities/gen_maxcut.py for each DIV0 (command in a comment).
	 * kTrahrhe: the pass writes <output>.maxcut.h with Trahrhe, exact and valid
	 *           for every DIV0 and every parameter value.
	 */
	enum class MaxcutSource { kScript, kTrahrhe };

	/** One field per JSON key of doc/passes/TpzTilingPass.md. */
	struct Options {
		/** "useMinVolume". */
		bool should_use_min_volume = false;
		/** "reductionTileAboveGap": where the reduction tile loop goes. Unset: chosen by the pass. */
		std::optional<bool> should_tile_reduction_above_gap;
		/** "tileReduction": tile the reduction dimension. */
		bool should_tile_reduction = true;
		/** "reductionExtent". */
		ReductionExtent reduction_extent = ReductionExtent::kAuto;
		/** "maxcut". */
		MaxcutSource maxcut_source = MaxcutSource::kScript;
		/**
		 * "clast": clast generation before tiling. optFirstLevel must stay -1 (every statement's, when
		 * given per statement): the pass does not support CLooG separation.
		 */
		GenClastPass::Options gen_clast = GenClastPass::Options::for_tiling();
	};

	TpzTilingPass();
	/** Throws std::invalid_argument when gen_clast asks for CLooG separation (optFirstLevel >= 0). */
	explicit TpzTilingPass(Options options);
	~TpzTilingPass() override;

	const Options &options() const {
		return options_;
	}

	Bundle apply(Bundle &&bundle) override;

	std::set<std::string_view> input_irs() const override {
		return {pesto::ir::OpenScopIR::kId};
	}
	std::optional<std::string_view> output_ir() const override {
		return pesto::ir::ClastIR::kId;
	}

  private:
	Options options_;
};

} // namespace pesto::pass
