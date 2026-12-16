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
ParamContextPass::ParamContextPass(ParamConstraint constraint)
	: IPass("param-context"), constraint_(std::move(constraint)) {}

ParamContextPass::~ParamContextPass() {}

Bundle ParamContextPass::apply(Bundle &&bundle) {
	auto *scop_ir = dynamic_cast<pesto::ir::OpenScopIR *>(bundle.get_ir());
	apply_param_constraint(scop_ir->c_scop(), this->constraint_);
	return std::move(bundle);
}
