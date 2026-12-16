/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "pipeline/MatchCriteriaPB.hpp"
#include "pipeline/PassManagerBuilder.hpp"
#include <pesto/pass/MatchCriteriaPass.hpp>

using namespace pesto::pipeline;

using pesto::pass::MatchCriteriaPass;

MatchCriteriaPB::MatchCriteriaPB() {
	logger_ = log::get_logger("pb/match-criteria");
}

MatchCriteriaPB::~MatchCriteriaPB() {}

std::unique_ptr<pesto::pass::IPass> MatchCriteriaPB::build(PassManagerBuilder &builder, const Json &j) {
	check_keys(get_id(), j, {"criteria", "then", "else"});
	if (!j.contains("criteria")) {
		config_error(get_id(), "option 'criteria' is required");
	}
	for (const char *branch : {"then", "else"}) {
		if (j.contains(branch) && !j[branch].is_array()) {
			config_error(get_id(), "option '" + std::string(branch) + "' must be an array of passes");
		}
	}
	MatchCriteriaPass::Options options;
	options.criteria = get_string(get_id(), "criteria", j["criteria"]);
	auto pass = std::make_unique<MatchCriteriaPass>(std::move(options));
	if (j.contains("then")) {
		for (auto &then_pass : j["then"]) {
			pass->add_then_pass(builder.build_pass(then_pass));
		}
	}
	if (j.contains("else")) {
		for (auto &else_pass : j["else"]) {
			pass->add_else_pass(builder.build_pass(else_pass));
		}
	}

	return pass;
}
