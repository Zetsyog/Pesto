/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "pipeline/CustomVecPragmaPB.hpp"
#include <pesto/pass/CustomVecPragmaPass.hpp>

using namespace pesto::pipeline;

CustomVecPragmaPB::CustomVecPragmaPB() {
	logger_ = log::get_logger("pb/custom-vec-pragma");
}

CustomVecPragmaPB::~CustomVecPragmaPB() {}

std::unique_ptr<pesto::pass::IPass> CustomVecPragmaPB::build(PassManagerBuilder &builder, const Json &j) {
	using pesto::pass::CustomVecPragmaPass;

	(void)builder;

	check_keys(get_id(), j, {"pragma"});
	if (!j.contains("pragma")) {
		config_error(get_id(), "option 'pragma' is required");
	}
	CustomVecPragmaPass::Options options;
	options.pragma = get_string(get_id(), "pragma", j["pragma"]);
	return std::make_unique<CustomVecPragmaPass>(std::move(options));
}
