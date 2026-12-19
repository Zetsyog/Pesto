/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <optional>
#include <set>
#include <string_view>

#include <pesto/ir/IslIR.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/Pass.hpp>

namespace pesto::pass {

/**
 * Converts the isl IR back into the OpenScop IR (`to-openscop`): the statements, the
 * scatterings of the schedule tree, and a `loop` extension for its parallel loops, which
 * codegen-cloog turns into OpenMP pragmas. Takes no option.
 */
class ToOpenScopPass : public IPass {
  public:
	ToOpenScopPass();
	~ToOpenScopPass() override;

	Bundle apply(Bundle &&bundle) override;
	std::set<std::string_view> input_irs() const override {
		return {pesto::ir::IslIR::kId};
	}
	std::optional<std::string_view> output_ir() const override {
		return pesto::ir::OpenScopIR::kId;
	}
};

} // namespace pesto::pass
