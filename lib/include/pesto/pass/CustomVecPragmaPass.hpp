/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <string>
#include <vector>

#include <cloog/cloog.h>
#include <pesto/pass/Pass.hpp>

namespace pesto {

namespace pass {

/**
 * A pass that will alter the clast
 * It will search for clast_for that are marked for vectorization
 * and will add the appropriate pragmas
 */
class CustomVecPragmaPass : public IPass {
  public:
	/** One field per JSON key of doc/passes/CustomVecPragmaPass.md. */
	struct Options {
		/** "pragma": the pragma put before each loop marked for vectorization. */
		std::string pragma = "GCC ivdep";
	};

	CustomVecPragmaPass();
	explicit CustomVecPragmaPass(Options options);
	~CustomVecPragmaPass() override;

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
