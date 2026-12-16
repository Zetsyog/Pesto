/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <vector>

#include <cloog/cloog.h>

#include <pesto/ir/IR.hpp>

namespace pesto {
namespace ir {

class ClastIR : public IR {
  public:
	static const std::string &get_id() {
		const static std::string kId = "clast";
		return kId;
	}

	std::vector<std::shared_ptr<std::string>> names;

	ClastIR(CloogState *cloog_state, CloogOptions *cloog_options, CloogProgram *cloog_program, struct clast_stmt *root,
			unsigned int stmts_nb)
		: names()
		, cloog_state_(cloog_state)
		, cloog_options_(cloog_options)
		, cloog_program_(cloog_program)
		, root_(root)
		, stmts_nb_(stmts_nb) {}
	virtual ~ClastIR();

	const std::string &id() const override {
		return ClastIR::get_id();
	}

	CloogState *get_cloog_state() const {
		return cloog_state_;
	}
	CloogOptions *get_cloog_options() const {
		return cloog_options_;
	}
	CloogProgram *get_cloog_program() const {
		return cloog_program_;
	}
	struct clast_stmt *get() const {
		return root_;
	}

	unsigned int get_stmts_nb() const {
		return stmts_nb_;
	}

  private:
	CloogState *cloog_state_;
	CloogOptions *cloog_options_;
	CloogProgram *cloog_program_;

	struct clast_stmt *root_;

	unsigned int stmts_nb_;
};

} // namespace ir
} // namespace pesto
