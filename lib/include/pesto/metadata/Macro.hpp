/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <string>
#include <vector>

#include <pesto/MetadataContainer.hpp>

namespace pesto::metadata {
/**
 * A metadata that holds a list of macros that will be included at the top of
 * the generated C code
 */
struct Macro {
	std::vector<std::string> preprocessed_list; // macro that will be resolved by the preprocessor
	std::vector<std::string>
		non_processed_list; // list of macros that should be included as is without any processing (e.g. for trahrhe)

	void define(std::string name, std::string value) {
		this->preprocessed_list.push_back("#define " + name + " " + value);
	}

	void define_func(std::string name, std::string args, std::string value) {
		this->preprocessed_list.push_back("#define " + name + "(" + args + ") " + value);
	}
};
} // namespace pesto::metadata
