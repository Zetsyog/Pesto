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
 * Converts the OpenScop IR into the isl IR (`to-isl`): the statements in isl, the tile dims
 * Pluto adds to domains folded into the schedule, and the schedule tree of the scatterings, per
 * the schedule contract (doc/schedule-contract.md). Takes no option.
 */
class ToIslPass : public IPass {
  public:
	ToIslPass();
	~ToIslPass() override;

	Bundle apply(Bundle &&bundle) override;
	std::set<std::string_view> input_irs() const override {
		return {pesto::ir::OpenScopIR::kId};
	}
	std::optional<std::string_view> output_ir() const override {
		return pesto::ir::IslIR::kId;
	}
};

} // namespace pesto::pass
