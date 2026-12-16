/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include "Options.hpp"
#include <pesto/pesto.hpp>

namespace pesto {

class CLI {

  public:
	CLI();

	int start(int argc, char **argv);

	void print_usage(std::ostream &out);
	void print_version(std::ostream &out);

  private:
	std::shared_ptr<spdlog::logger> logger_;

	std::unique_ptr<Options> parse_options(int argc, char **argv);

	/** Reads an OpenScop file (--readscop). The result has no source region: it cannot be emitted as C. */
	Bundle read_scop_file(const std::filesystem::path &input_path, const std::filesystem::path &output_path);

	static bool has_generated_source(const Bundle &bundle);
};

} // namespace pesto