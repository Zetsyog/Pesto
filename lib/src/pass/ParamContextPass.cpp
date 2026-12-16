/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/ParamContextPass.hpp>
#include <pesto/pass/Pass.hpp>

using namespace pesto::pass;
using namespace pesto;

// ParamContextPass
ParamContextPass::ParamContextPass() : ParamContextPass(Options()) {}

ParamContextPass::ParamContextPass(Options options) : IPass("param-context"), options_(std::move(options)) {}

ParamContextPass::~ParamContextPass() {}

Bundle ParamContextPass::apply(Bundle &&bundle) {
	auto *scop_ir = dynamic_cast<pesto::ir::OpenScopIR *>(bundle.get_ir());
	apply_param_constraint(scop_ir->c_scop(), options_.constraint);
	return std::move(bundle);
}
