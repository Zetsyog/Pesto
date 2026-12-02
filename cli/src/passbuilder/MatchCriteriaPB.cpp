/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/pass/MatchCriteria.hpp>
#include <pesto/passbuilder/MatchCriteriaPB.hpp>

using namespace pesto::builder;

using pesto::pass::MatchCriteriaPass;

MatchCriteriaPB::MatchCriteriaPB() {
	logger = log::get_logger("pb/match-criteria");
}

MatchCriteriaPB::~MatchCriteriaPB() {}

std::unique_ptr<pesto::pass::IPass> MatchCriteriaPB::build(PassManagerBuilder &builder, const json &j) {
	auto pass = std::make_unique<MatchCriteriaPass>();

	checkKeys(getID(), j, {"criteria", "then", "else"});
	if (!j.contains("criteria")) {
		configError(getID(), "option 'criteria' is required");
	}
	for (const char *branch : {"then", "else"}) {
		if (j.contains(branch) && !j[branch].is_array()) {
			configError(getID(), "option '" + std::string(branch) + "' must be an array of passes");
		}
	}
	pass->setCriteria(getString(getID(), "criteria", j["criteria"]));
	if (j.contains("then")) {
		for (auto &thenPass : j["then"]) {
			pass->addThenPass(builder.buildPass(thenPass));
		}
	}
	if (j.contains("else")) {
		for (auto &elsePass : j["else"]) {
			pass->addElsePass(builder.buildPass(elsePass));
		}
	}

	return pass;
}
