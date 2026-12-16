/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/ir/ClastIR.hpp>
#include <pesto/pass/CustomVecPragmaPass.hpp>
#include <pesto/pass/GenClastPass.hpp>
#include <pesto/support/clast.h>

#include <functional>

using pesto::Bundle;
using pesto::ir::ClastIR;
using pesto::pass::CustomVecPragmaPass;

CustomVecPragmaPass::CustomVecPragmaPass() : CustomVecPragmaPass(Options()) {}

CustomVecPragmaPass::CustomVecPragmaPass(Options options)
	: pesto::pass::IPass("clast-vec-pragma"), options_(std::move(options)) {}

CustomVecPragmaPass::~CustomVecPragmaPass() {}

std::set<std::string_view> CustomVecPragmaPass::input_irs() const {
	return {pesto::ir::ClastIR::kId};
}

std::optional<std::string_view> CustomVecPragmaPass::output_ir() const {
	return pesto::ir::ClastIR::kId;
}

void find_vec_loop_recursive(std::function<void(clast_for *)> callback, clast_stmt *stmt) {
	if (stmt == nullptr) {
		return;
	}

	if (CLAST_STMT_IS_A(stmt, stmt_for)) {
		auto for_stmt = (clast_for *)stmt;
		if (for_stmt->parallel & CLAST_PARALLEL_VEC) {
			callback(for_stmt);
		}
	}

	if (pesto_clast_stmt_is_branch(stmt)) {
		find_vec_loop_recursive(callback, pesto_clast_branch_deeper_next(stmt));
	}

	find_vec_loop_recursive(callback, stmt->next);
}

Bundle CustomVecPragmaPass::apply(Bundle &&bundle) {
	ClastIR *clast_ir = bundle.ir_as<pesto::ir::ClastIR>();

	clast_stmt *root = clast_ir->root();

	// we want to do a depth first traversal of the clast
	find_vec_loop_recursive(
		[this](clast_for *for_stmt) {
			for_stmt->parallel |= CLAST_PARALLEL_USER;
			if (for_stmt->user_directive != nullptr) {
				free(for_stmt->user_directive);
			}
			for_stmt->user_directive = strdup(options_.pragma.c_str());
		},
		root);
	return std::move(bundle);
}
