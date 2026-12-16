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
	MatchCriteriaPass();
	virtual ~MatchCriteriaPass();

	virtual Bundle apply(Bundle &&bundle) override;
	virtual std::set<std::string> input_ir() const override {
		return {pesto::ir::OpenScopIR::get_id()};
	};
	virtual std::string output_ir() const override {
		return {pesto::ir::OpenScopIR::get_id()};
	};

	void set_criteria(std::string criteria);
	void add_then_pass(std::unique_ptr<IPass> pass);
	void add_else_pass(std::unique_ptr<IPass> pass);

  private:
	std::string criteria_;
	pesto::PassManager then_pass_manager_;
	pesto::PassManager else_pass_manager_;

	std::unordered_map<std::string, double> variables_;
	mu::Parser parser_;
};

} // namespace pass

} // namespace pesto
