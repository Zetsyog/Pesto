/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <pesto/PassManager.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/Pass.hpp>

#include <map>
#include <unordered_map>

#include <muParser.h>

namespace pesto {

namespace pass {

/**
 * A pass that dumps the osl representation of each scop of the program
 * Useful for debugging
 */
class DumpOslPass : public IPass {
  public:
	/** The pass has no JSON key. */
	struct Options {
		/** The files are <path_prefix>.0.scop, <path_prefix>.1.scop, ... */
		std::string path_prefix = "dump.osl";
	};

	DumpOslPass();
	explicit DumpOslPass(Options options);
	~DumpOslPass() override;

	const Options &options() const {
		return options_;
	}

	Bundle apply(Bundle &&bundle) override;
	std::set<std::string> input_ir() const override {
		return {pesto::ir::OpenScopIR::get_id()};
	}
	std::string output_ir() const override {
		return pesto::ir::OpenScopIR::get_id();
	}

  private:
	Options options_;
	int dump_count_ = 0;
};

} // namespace pass

} // namespace pesto
