/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/GenClastPass.hpp>
#include <pesto/pass/Pass.hpp>

namespace pesto {

namespace pass {

/**
 * A pass that generate C code from a Program
 * For each OslScop it will look for a ClastHolder, and use the clast to
 * generate C code
 * Else it will use cloog on the openscop representation of the OslScop
 */
class CloogCodegenPass : public IPass {
  public:
	/** The JSON keys of `codegen-cloog` are those of GenClastPass. */
	struct Options {
		/** Clast generation, when the input is still OpenScop. */
		GenClastPass::Options gen_clast;
	};

	CloogCodegenPass();
	explicit CloogCodegenPass(Options options);
	~CloogCodegenPass() override;

	const Options &options() const {
		return options_;
	}

	Bundle apply(Bundle &&bundle) override;
	std::set<std::string_view> input_irs() const override;
	std::optional<std::string_view> output_ir() const override;

  private:
	Options options_;
};

} // namespace pass

} // namespace pesto
