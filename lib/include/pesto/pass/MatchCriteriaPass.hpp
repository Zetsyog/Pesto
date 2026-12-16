/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <pesto/PassManager.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/Pass.hpp>

#include <memory>
#include <set>
#include <string>

namespace pesto {

namespace pass {

class MatchCriteriaPass : public IPass {
  public:
	/** One field per JSON key of doc/passes/MatchCriteriaPass.md; "then" and "else" are add_*_pass(). */
	struct Options {
		/** "criteria": a muparser expression of scop_max_it and stmt_nb. */
		std::string criteria;
	};

	MatchCriteriaPass();
	explicit MatchCriteriaPass(Options options);
	~MatchCriteriaPass() override;

	const Options &options() const {
		return options_;
	}

	/** Appends a pass to the pipeline run when the criteria holds ("then"). */
	void add_then_pass(std::unique_ptr<IPass> pass);
	/** Appends a pass to the pipeline run when it does not ("else"). */
	void add_else_pass(std::unique_ptr<IPass> pass);

	Bundle apply(Bundle &&bundle) override;
	std::set<std::string_view> input_irs() const override {
		return {pesto::ir::OpenScopIR::kId};
	}
	/** Unknown: the "then" and "else" pipelines may end on different IRs. */
	std::optional<std::string_view> output_ir() const override {
		return std::nullopt;
	}

  private:
	Options options_;
	pesto::PassManager then_pass_manager_;
	pesto::PassManager else_pass_manager_;
};

} // namespace pass

} // namespace pesto
