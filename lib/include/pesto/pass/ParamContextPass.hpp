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
	/** One field per JSON key of doc/passes/ParamContextPass.md. */
	struct Options {
		/** "value": the constraint added to the scop context. Default: every parameter >= 0. */
		ParamConstraint constraint;
	};

	ParamContextPass();
	explicit ParamContextPass(Options options);
	~ParamContextPass() override;

	const Options &options() const {
		return options_;
	}

	Bundle apply(Bundle &&bundle) override;
	std::set<std::string_view> input_irs() const override {
		return {pesto::ir::OpenScopIR::kId};
	}
	std::optional<std::string_view> output_ir() const override {
		return pesto::ir::OpenScopIR::kId;
	}

  private:
	Options options_;
};

} // namespace pass

} // namespace pesto
