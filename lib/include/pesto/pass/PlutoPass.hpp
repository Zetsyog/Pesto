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

#include <pesto/PlutoWrapper.hpp>
#include <pesto/pass/Pass.hpp>

namespace pesto::pass {

/**
 * Runs Pluto on the scop (`pluto`): scheduling, and tiling and parallelization when asked. See
 * doc/passes/PlutoPass.md.
 */
class PlutoPass : public IPass {
  public:
	/** One field per JSON key of doc/passes/PlutoPass.md. */
	struct Options {
		/** "check_legality": check that Pluto's schedule respects the dependences of the original one. */
		bool should_check_legality = true;

		/** The other keys of "options": Pluto's own options. */
		PlutoWrapper::Options pluto;
	};

	PlutoPass();
	/** Throws std::invalid_argument when a tile size is not strictly positive, or there is none. */
	explicit PlutoPass(Options options);
	~PlutoPass() override;

	const Options &options() const {
		return options_;
	}

	Bundle apply(Bundle &&bundle) override;
	std::set<std::string_view> input_irs() const override;
	std::optional<std::string_view> output_ir() const override;

  private:
	Options options_;
};

} // namespace pesto::pass
