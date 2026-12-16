/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "pipeline/CloogCodegenPB.hpp"
#include "pipeline/GenClastPB.hpp"
#include "pipeline/PassManagerBuilder.hpp"
#include <pesto/pass/CloogCodegenPass.hpp>

using namespace pesto::pipeline;

CloogCodegenPB::CloogCodegenPB() {
	logger_ = log::get_logger("pb/codegen-cloog");
}

CloogCodegenPB::~CloogCodegenPB() {}

std::unique_ptr<pesto::pass::IPass> CloogCodegenPB::build(PassManagerBuilder &builder, const Json &j) {
	auto clast_pb = builder.get_pass_builder(GenClastPB::get_id());
	if (!clast_pb.has_value()) {
		logger_->error("GenClastPB pass builder not found: CloogCodegenPass needs it for its clast options.");
		throw std::runtime_error("GenClastPB pass builder not found");
	}
	pass::CloogCodegenPass::Options options;
	static_cast<GenClastPB &>(clast_pb->get()).configure(options.gen_clast, j);
	return std::make_unique<pass::CloogCodegenPass>(std::move(options));
}
