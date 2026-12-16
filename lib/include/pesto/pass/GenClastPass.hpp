/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <string>
#include <vector>

#include <cloog/cloog.h>

#include <pesto/ParamConstraint.hpp>
#include <pesto/ir/ClastIR.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/Pass.hpp>

namespace pesto {

namespace pass {

/**
 * Generates a CLooG AST (clast) from the OpenScop IR (`clast-gen`).
 * Its options are those of CLooG, see doc/passes/GenClastPass.md.
 */
class GenClastPass : public IPass {
  public:
	/** One field per JSON key of doc/passes/GenClastPass.md. */
	struct Options {
		/** "codegenContext": constraint added to the parameter context. Default: every parameter >= 0. */
		ParamConstraint codegen_context = ParamConstraint(0);
		/** "optFirstLevel", as a number: first level CLooG optimizes (-f). */
		int opt_first_level = 1;
		/** "optLastLevel", as a number: last level CLooG optimizes (-l), -1 for all. */
		int opt_last_level = -1;
		/** "optFirstLevel", one level per statement. When set, it replaces opt_first_level. */
		std::vector<int> stmt_opt_first_levels;
		/** "optLastLevel", one level per statement. When set, it replaces opt_last_level. */
		std::vector<int> stmt_opt_last_levels;
		/** "stopLevel": level at which code generation stops (-stop), -1 for none. */
		int stop_level = -1;
		/** "simpleHulls": compute simple hulls (-sh). */
		bool should_compute_simple_hulls = false;
		/** "firstUnrollDimension": first dimension to unroll (-first-unroll), -1 for none. */
		int first_unroll_dimension = -1;
		/** "backtrack": use backtracking (-backtrack). */
		bool should_backtrack = false;
		/** "spreadEqualities": spread equalities (-esp). */
		bool should_spread_equalities = true;
		/** CLooG's polyhedra simplification (no JSON key; false is -nosimplify). */
		bool should_simplify = true;
		/**
		 * "convexHull": isl's convex hull algorithm, "fm" (true, Fourier-Motzkin) or "wrap" (false, isl's
		 * default). Both are exact; wrapping blows up on the high-dimensional unions of tiled multi-statement
		 * schedules (3mm: 50 s vs 0.5 s, identical code).
		 */
		bool should_use_convex_hull_fm = true;

		/** The options the tiling passes start from: optFirstLevel -1, optLastLevel 1. */
		static Options for_tiling();
	};

	GenClastPass();
	explicit GenClastPass(Options options);
	~GenClastPass() override;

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

} // namespace pass

} // namespace pesto
