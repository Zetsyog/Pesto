/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "passbuilder/CloogCodegenPB.hpp"
#include "passbuilder/GenClastPB.hpp"
#include <pesto/pass/CloogCodegenPass.hpp>

using namespace pesto::builder;

CloogCodegenPB::CloogCodegenPB() {
	logger_ = log::get_logger("pb/codegen-cloog");
}

CloogCodegenPB::~CloogCodegenPB() {}

std::unique_ptr<pesto::pass::IPass> CloogCodegenPB::build(PassManagerBuilder &builder, const Json &j) {
	(void)builder;
	(void)j;

	auto pass = std::make_unique<pass::CloogCodegenPass>();

	auto clast_pb = builder.get_pass_builder(GenClastPB::get_id());
	if (!clast_pb.has_value()) {
		logger_->error(
			"GenClastPB pass builder not found. CloogCodegenPass requires GenClastPass to be generated. Skipping.");
		throw std::runtime_error("GenClastPB pass builder not found");
	}
	std::unique_ptr<pass::GenClastPass> clast_pass = std::unique_ptr<pass::GenClastPass>(
		static_cast<pass::GenClastPass *>(clast_pb->get().build(builder, j).release()));

	if (clast_pass) {
		pass->set_gen_clast_pass(std::move(clast_pass));
	} else {
		logger_->error("Could not create clast pass");
	}

	return pass;
}
