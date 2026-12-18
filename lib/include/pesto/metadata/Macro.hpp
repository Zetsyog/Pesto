/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <string>
#include <vector>

namespace pesto::metadata {

/**
 * Lines that emit_source() puts before the generated code, filled by the passes.
 */
struct Macro {
	/**
	 * Lines the preprocessor expands into the generated code and then drops: usually the
	 * statement macros (`#define S1(i) ...`).
	 */
	std::vector<std::string> to_preprocess;
	/** Lines copied as they are at the top of the output: includes, DIVn defaults, comments. */
	std::vector<std::string> verbatim;

	/** Adds `#define name value` to to_preprocess. */
	void define(const std::string &name, const std::string &value) {
		to_preprocess.push_back("#define " + name + " " + value);
	}

	/** Adds `#define name(args) value` to to_preprocess. */
	void define_func(const std::string &name, const std::string &args, const std::string &value) {
		to_preprocess.push_back("#define " + name + "(" + args + ") " + value);
	}
};

} // namespace pesto::metadata
