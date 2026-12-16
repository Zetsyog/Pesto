/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "passbuilder/ParamContextPB.hpp"
#include "passbuilder/ParamConstraintJson.hpp"
#include <pesto/pass/ParamContextPass.hpp>

using namespace pesto::builder;

ParamContextPB::ParamContextPB() {
	logger_ = log::get_logger("pb/param-context");
}

ParamContextPB::~ParamContextPB() {}

std::unique_ptr<pesto::pass::IPass> ParamContextPB::build(PassManagerBuilder &builder, const Json &j) {
	(void)builder;

	check_keys(get_id(), j, {"value"});
	if (!j.contains("value")) {
		config_error(get_id(), "option 'value' is required");
	}

	pesto::pass::ParamContextPass::Options options;
	options.constraint = parse_param_constraint(j["value"], "value", *logger_);
	return std::make_unique<pesto::pass::ParamContextPass>(std::move(options));
}