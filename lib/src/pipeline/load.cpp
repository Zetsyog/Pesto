/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/pipeline/load.hpp>

#include <fstream>
#include <stdexcept>
#include <string>

#include <pesto/log/logging.hpp>

#include "pipeline/PassManagerBuilder.hpp"

namespace pesto::pipeline {

namespace {

PassManager build(const Json &j) {
	return PassManagerBuilder::create_default()->build(j);
}

} // namespace

PassManager load_pipeline(const std::filesystem::path &json_file) {
	log::get_logger("pm-builder")->info("Building pass manager from {}", json_file.string());
	std::ifstream file(json_file);
	if (!file.is_open()) {
		throw std::runtime_error("Could not open pipeline configuration " + json_file.string());
	}
	Json j;
	try {
		file >> j;
	} catch (const Json::parse_error &e) {
		throw std::invalid_argument("Could not parse pipeline configuration " + json_file.string() + ": " + e.what());
	}
	return build(j);
}

PassManager load_pipeline_from_string(std::string_view json) {
	Json j;
	try {
		j = Json::parse(json.begin(), json.end());
	} catch (const Json::parse_error &e) {
		throw std::invalid_argument(std::string("Could not parse pipeline configuration: ") + e.what());
	}
	return build(j);
}

} // namespace pesto::pipeline
