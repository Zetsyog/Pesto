/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "pipeline/ToIslPB.hpp"
#include <pesto/pass/ToIslPass.hpp>

using namespace pesto::pipeline;

ToIslPB::ToIslPB() {
	logger_ = log::get_logger("pb/to-isl");
}

ToIslPB::~ToIslPB() = default;

std::unique_ptr<pesto::pass::IPass> ToIslPB::build(PassManagerBuilder &builder, const Json &j) {
	(void)builder;
	check_keys(get_id(), j, {});
	return std::make_unique<pesto::pass::ToIslPass>();
}
