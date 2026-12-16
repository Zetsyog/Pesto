/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <iostream>

#include <assert.h>
#include <getopt.h>

#include "Options.hpp"

using namespace pesto;

Options::Options()
	: config_path_(std::nullopt), read_scop_(0), debug_(0), quiet_(0), print_usage_(0), print_version_(0), indent_(0) {}

bool Options::read_scop() {
	return this->read_scop_ != 0;
}
std::filesystem::path Options::input_path() {
	// input path is required, should have been checked in build()
	if (!input_.has_value()) {
		throw std::runtime_error("Input path is not set");
	}
	return this->input_.value();
}
std::filesystem::path Options::output_path() {
	// output path is optional, if not set it will be derived from input path
	// this case should not exist at this point, as output path is set to a default value in build() if not provided by
	// user
	if (!output_.has_value()) {
		throw std::runtime_error("Output path is not set");
	}
	return this->output_.value();
}
std::optional<std::string> Options::config_path() {
	return this->config_path_;
}
bool Options::debug() {
	return this->debug_ != 0;
}
bool Options::quiet() {
	return this->quiet_ != 0;
}
bool Options::print_usage() {
	return this->print_usage_ != 0;
}
bool Options::print_version() {
	return this->print_version_ != 0;
}

bool Options::indent() {
	return this->indent_ != 0;
}

bool Options::is_valid() {
	if (this->input_.has_value()) {
		return true;
	}

	if (this->print_usage() || this->print_version()) {
		return true;
	}

	return false;
}

std::unique_ptr<Options> Options::build(int argc, char **argv) {
	auto opt = std::make_unique<Options>();

	// getopt keeps process-wide state; each build parses a fresh argument list.
	optind = 0;
	int c;
	while (1) {
		struct option long_options[] = {{"readscop", no_argument, &opt->read_scop_, 1},
										{"config", required_argument, 0, 'c'},
										{"output", required_argument, 0, 'o'},
										{"indent", no_argument, 0, 'i'},
										{"help", no_argument, 0, 'h'},
										{"version", no_argument, 0, 'v'},
										{"debug", no_argument, &opt->debug_, 1},
										{"quiet", no_argument, 0, 'q'},
										{0, 0, 0, 0}};

		int option_index = 0;

		c = getopt_long(argc, argv, "hiqvc:o:", long_options, &option_index);

		// detect end of options
		if (c == -1)
			break;

		switch (c) {
		case 0:
			break;
		case 'c':
			opt->config_path_ = std::string(optarg);
			break;
		case 'o':
			opt->output_ = optarg;
			break;
		case 'i':
			opt->indent_ = 1;
			break;
		case 'q':
			opt->quiet_ = 1;
			break;
		case 'h':
			opt->print_usage_ = 1;
			break;
		case 'v':
			opt->print_version_ = 1;
			break;
		case '?':
			throw std::invalid_argument("Unknown option or missing option argument");
		default:
			throw std::logic_error("Unexpected option");
		}
	}
	if (opt->debug_ && opt->quiet_) {
		throw std::invalid_argument("--debug and --quiet cannot be used together");
	}
	if (argc - optind > 1) {
		throw std::invalid_argument("Expected exactly one input file");
	}
	if (optind < argc) {
		opt->input_ = argv[optind];
	}

	if (!opt->output_.has_value() && opt->input_.has_value()) {
		opt->output_ = opt->input_->stem().string() + ".pesto.c";
	}

	return opt;
}
