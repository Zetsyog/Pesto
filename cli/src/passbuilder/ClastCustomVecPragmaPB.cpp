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
	logger_ = log::get_logger("pb/custom-vec-pragma");
}

ClastCustomVecPragmaPB::~ClastCustomVecPragmaPB() {}

std::unique_ptr<pesto::pass::IPass> ClastCustomVecPragmaPB::build(PassManagerBuilder &builder, const Json &j) {
	using pesto::pass::CustomVecPragmaPass;

	(void)builder;

	std::unique_ptr<CustomVecPragmaPass> pass = std::make_unique<CustomVecPragmaPass>();

	check_keys(get_id(), j, {"pragma"});
	if (!j.contains("pragma")) {
		config_error(get_id(), "option 'pragma' is required");
	}
	pass->set_pragma(get_string(get_id(), "pragma", j["pragma"]));

	return pass;
}
