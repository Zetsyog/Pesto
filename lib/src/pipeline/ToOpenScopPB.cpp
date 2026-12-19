/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "pipeline/ToOpenScopPB.hpp"
#include <pesto/pass/ToOpenScopPass.hpp>

using namespace pesto::pipeline;

ToOpenScopPB::ToOpenScopPB() {
	logger_ = log::get_logger("pb/to-openscop");
}

ToOpenScopPB::~ToOpenScopPB() = default;

std::unique_ptr<pesto::pass::IPass> ToOpenScopPB::build(PassManagerBuilder &builder, const Json &j) {
	(void)builder;
	check_keys(get_id(), j, {});
	return std::make_unique<pesto::pass::ToOpenScopPass>();
}
