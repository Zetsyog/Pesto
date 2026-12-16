/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace pesto {

class Options {
  public:
	static std::unique_ptr<Options> build(int argc, char **argv);

	Options();

	std::filesystem::path input_path();
	std::filesystem::path output_path();

	std::optional<std::string> config_path();
	bool read_scop();
	bool debug();
	bool quiet();
	bool print_usage();
	bool print_version();
	bool indent();

	bool is_valid();

  private:
	std::optional<std::filesystem::path> input_;
	std::optional<std::filesystem::path> output_;
	std::optional<std::string> config_path_;
	int read_scop_;
	int debug_;
	int quiet_;
	int print_usage_;
	int print_version_;
	int indent_;
};

} // namespace pesto
