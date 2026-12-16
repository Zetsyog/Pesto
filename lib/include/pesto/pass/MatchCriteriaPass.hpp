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

#include <map>
#include <unordered_map>

#include <muParser.h>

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
	std::set<std::string> input_ir() const override {
		return {pesto::ir::OpenScopIR::get_id()};
	}
	std::string output_ir() const override {
		return pesto::ir::OpenScopIR::get_id();
	}

  private:
	Options options_;
	pesto::PassManager then_pass_manager_;
	pesto::PassManager else_pass_manager_;

	std::unordered_map<std::string, double> variables_;
	mu::Parser parser_;
};

} // namespace pass

} // namespace pesto
