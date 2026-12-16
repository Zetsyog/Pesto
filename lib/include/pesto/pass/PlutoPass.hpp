/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <pesto/PlutoWrapper.hpp>
#include <pesto/pass/Pass.hpp>

#include <isl/ctx.h>
#include <isl/union_map.h>
#include <isl/union_set.h>

#include <pluto/pluto.h>

namespace pesto {

namespace pass {

/**
 * A generic pass that runs Pluto on each OslScop of the program
 */
class PlutoPass : public IPass {
  public:
	/**
	 * pesto's own options of the pass. Pluto's options (the "options" object of the JSON configuration,
	 * named as in Pluto) are set on pluto().
	 */
	struct Options {
		/** "check_legality": check that Pluto's schedule respects the dependences of the original one. */
		bool should_check_legality = true;
	};

	PlutoPass();
	explicit PlutoPass(Options options);
	~PlutoPass() override;

	const Options &options() const {
		return options_;
	}

	/** Pluto and its options (PlutoOptions, pluto/pluto.h). */
	PlutoWrapper &pluto() {
		return pluto_;
	}
	const PlutoWrapper &pluto() const {
		return pluto_;
	}

	Bundle apply(Bundle &&bundle) override;
	std::set<std::string_view> input_irs() const override;
	std::optional<std::string_view> output_ir() const override;

  private:
	Options options_;
	PlutoWrapper pluto_;
};

} // namespace pass

} // namespace pesto
