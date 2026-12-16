/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "passbuilder/ClastCustomVecPragmaPB.hpp"
#include <pesto/pass/CustomVecPragmaPass.hpp>

using namespace pesto::builder;

ClastCustomVecPragmaPB::ClastCustomVecPragmaPB() {
	logger = log::get_logger("pb/custom-vec-pragma");
}

ClastCustomVecPragmaPB::~ClastCustomVecPragmaPB() {}

std::unique_ptr<pesto::pass::IPass> ClastCustomVecPragmaPB::build(PassManagerBuilder &builder, const json &j) {
	using pesto::pass::CustomVecPragmaPass;

	(void)builder;

	std::unique_ptr<CustomVecPragmaPass> pass = std::make_unique<CustomVecPragmaPass>();

	checkKeys(getID(), j, {"pragma"});
	if (!j.contains("pragma")) {
		configError(getID(), "option 'pragma' is required");
	}
	pass->setPragma(getString(getID(), "pragma", j["pragma"]));

	return pass;
}
