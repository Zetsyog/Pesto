/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <pesto/ParamConstraint.hpp>
#include <pesto/PassManager.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/Pass.hpp>

namespace pesto {

namespace pass {

/**
 * A pass that adds a constraint on the global parameters to the scop context.
 * Unlike GenClastPass::codegenContext, the constraint is visible to every
 * later pass (e.g. Pluto), not only to code generation.
 */
class ParamContextPass : public IPass {
  public:
	explicit ParamContextPass(ParamConstraint constraint);
	virtual ~ParamContextPass();

	virtual Bundle apply(Bundle &&bundle) override;
	virtual std::set<std::string> input_ir() const override {
		return {pesto::ir::OpenScopIR::get_id()};
	};
	virtual std::string output_ir() const override {
		return {pesto::ir::OpenScopIR::get_id()};
	};

  private:
	ParamConstraint constraint_;
};

} // namespace pass

} // namespace pesto
