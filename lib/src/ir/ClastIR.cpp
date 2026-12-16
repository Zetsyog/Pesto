/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/ir/ClastIR.hpp>

pesto::ir::ClastIR::~ClastIR() {
	if (root_) {
		cloog_clast_free(root_);
	}
	if (cloog_program_) {
		cloog_program_free(cloog_program_);
	}
	if (cloog_options_) {
		cloog_options_free(cloog_options_);
	}
	if (cloog_state_) {
		cloog_state_free(cloog_state_);
	}
}