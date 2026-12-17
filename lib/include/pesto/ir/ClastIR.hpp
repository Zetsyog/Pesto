/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <cloog/cloog.h>

#include <pesto/ir/IR.hpp>

namespace pesto::ir {

/**
 * A CLooG AST (clast) and the CLooG objects it was generated with: the IR of the tiling passes
 * and of code generation.
 *
 * The IR owns the state, options, program and root it is given, and frees them in its
 * destructor. Strings the clast points to (iterator or bound names added by a pass) must live
 * as long as it: store them with keep_alive().
 */
class ClastIR : public IR {
  public:
	static constexpr std::string_view kId = "clast";

	/** Takes ownership of every argument. */
	ClastIR(CloogState *cloog_state, CloogOptions *cloog_options, CloogProgram *cloog_program, struct clast_stmt *root,
			unsigned int statement_count)
		: cloog_state_(cloog_state)
		, cloog_options_(cloog_options)
		, cloog_program_(cloog_program)
		, root_(root)
		, statement_count_(statement_count) {}
	~ClastIR() override;

	ClastIR(const ClastIR &) = delete;
	ClastIR &operator=(const ClastIR &) = delete;

	std::string_view id() const override {
		return kId;
	}

	/** The CLooG objects the clast was generated with, still owned by this IR. */
	CloogState *cloog_state() const {
		return cloog_state_;
	}
	CloogOptions *cloog_options() const {
		return cloog_options_;
	}
	CloogProgram *cloog_program() const {
		return cloog_program_;
	}
	/** The root of the clast. */
	struct clast_stmt *root() const {
		return root_;
	}

	/** The number of statements of the scop the clast was generated from. */
	unsigned int statement_count() const {
		return statement_count_;
	}

	/**
	 * Stores `text` for the lifetime of this IR and returns its characters, to put in the clast
	 * (as a clast_name or an iterator). The pointer stays valid until the IR is destroyed.
	 */
	const char *keep_alive(std::string text) {
		kept_alive_.push_back(std::make_unique<std::string>(std::move(text)));
		return kept_alive_.back()->c_str();
	}

  private:
	CloogState *cloog_state_;
	CloogOptions *cloog_options_;
	CloogProgram *cloog_program_;

	struct clast_stmt *root_;

	unsigned int statement_count_;

	std::vector<std::unique_ptr<std::string>> kept_alive_;
};

} // namespace pesto::ir
