/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/pass/clast/CustomVecPragma.hpp>
#include <pesto/passbuilder/ClastCustomVecPragmaPB.hpp>

using namespace pesto::builder;

ClastCustomVecPragmaPB::ClastCustomVecPragmaPB() {
	logger = log::get_logger("pb/custom-vec-pragma");
}

ClastCustomVecPragmaPB::~ClastCustomVecPragmaPB() {}

std::unique_ptr<pesto::pass::IPass> ClastCustomVecPragmaPB::build(PassManagerBuilder &builder, const json &j) {
	using pesto::pass::CustomVecPragma;

	(void)builder;

	std::unique_ptr<CustomVecPragma> pass = std::make_unique<CustomVecPragma>();

	checkKeys(getID(), j, {"pragma"});
	if (!j.contains("pragma")) {
		configError(getID(), "option 'pragma' is required");
	}
	pass->setPragma(getString(getID(), "pragma", j["pragma"]));

	return pass;
}
