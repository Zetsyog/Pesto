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
 * A pass that generates a clast from an openscop representation
 * The clast is stored in a ClastHolder for each OslScop
 */
class GenClastPass : public IPass {
  public:
	// constraint added to the parameter context before code generation
	ParamConstraint codegen_context; // default: every parameter >= 0
	int cloog_l;					 // cloog last optimization level
	int cloog_f;					 // cloog first optimization level
	int cloog_stop;					 // level to stop code generation
	int cloog_sh;					 // 1 for computing simple hulls
	int cloog_first_unroll;			 // The first dimension to unroll
	int cloog_backtrack;			 // 1 to use backtrack
	int cloog_no_simplify;			 // 1 to not simplify the polyhedra
	int cloog_esp;
	/** isl convex hull algorithm used by CLooG: true = Fourier-Motzkin, false =
	 *  wrapping (isl's default). Both are exact; wrapping blows up on the
	 *  high-dimensional unions of tiled multi-statement schedules (3mm: 50 s
	 *  vs 0.5 s, identical code). */
	bool should_use_convex_hull_fm = true;
	// last level to optimize, statement-wise.
	std::vector<int> stmt_last_opt_level;
	// first level to optimize, statement-wise.
	std::vector<int> stmt_first_opt_level;

	GenClastPass();
	virtual ~GenClastPass();

	virtual Bundle apply(Bundle &&bundle) override;
	virtual std::set<std::string> input_ir() const override {
		return {pesto::ir::OpenScopIR::get_id()};
	};
	virtual std::string output_ir() const override {
		return pesto::ir::ClastIR::get_id();
	}
};

} // namespace pass

} // namespace pesto
