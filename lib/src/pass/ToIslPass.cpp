/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/pass/ToIslPass.hpp>

#include <memory>

using pesto::pass::ToIslPass;

ToIslPass::ToIslPass() : IPass("to-isl") {}

ToIslPass::~ToIslPass() = default;

pesto::Bundle ToIslPass::apply(Bundle &&bundle) {
	osl_scop_p scop = bundle.ir<pesto::ir::OpenScopIR>().release();
	auto ir = std::make_unique<pesto::ir::IslIR>(scop);
	if (logger_->should_log(spdlog::level::debug)) {
		for (const std::string &violation : pesto::ir::check_schedule_contract(*ir))
			logger_->warn("schedule contract: {}", violation);
	}
	bundle.set_ir(std::move(ir));
	return std::move(bundle);
}
