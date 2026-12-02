/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/pass/ParamContext.hpp>
#include <pesto/passbuilder/ParamConstraintJson.hpp>
#include <pesto/passbuilder/ParamContextPB.hpp>

using namespace pesto::builder;

ParamContextPB::ParamContextPB() {
	logger = log::get_logger("pb/param-context");
}

ParamContextPB::~ParamContextPB() {}

std::unique_ptr<pesto::pass::IPass> ParamContextPB::build(PassManagerBuilder &builder, const json &j) {
	(void)builder;

	checkKeys(getID(), j, {"value"});
	if (!j.contains("value")) {
		configError(getID(), "option 'value' is required");
	}

	auto pass = std::make_unique<pesto::pass::ParamContextPass>(parseParamConstraint(j["value"], "value", *logger));

	return pass;
}