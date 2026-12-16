/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <algorithm>
#include <fstream>
#include <iostream>
#include <vector>

#include "PassBuilder.hpp"
#include "passbuilder/ClastCustomVecPragmaPB.hpp"
#include "passbuilder/ClastParamTilingPB.hpp"
#include "passbuilder/CloogCodegenPB.hpp"
#include "passbuilder/DumpOsl.hpp"
#include "passbuilder/GenClastPB.hpp"
#include "passbuilder/MatchCriteriaPB.hpp"
#include "passbuilder/ParamContextPB.hpp"
#include "passbuilder/PlutoPB.hpp"
#include "passbuilder/SkewPB.hpp"
#include "passbuilder/TpzTilingPB.hpp"

using namespace pesto::builder;

PassManagerBuilder::PassManagerBuilder() {
	logger_ = log::get_logger("pm-builder");
}

PassManagerBuilder::~PassManagerBuilder() {}

std::unique_ptr<PassManagerBuilder> PassManagerBuilder::create_default() {
	std::unique_ptr<PassManagerBuilder> pm = std::make_unique<PassManagerBuilder>();

	// Register the pass builders
	pm->register_pass_builder(GenClastPB::get_id(), std::make_unique<GenClastPB>());
	pm->register_pass_builder(CloogCodegenPB::get_id(), std::make_unique<CloogCodegenPB>());
	pm->register_pass_builder(PlutoPB::get_id(), std::make_unique<PlutoPB>());
	pm->register_pass_builder(ClastParamTilingPB::get_id(), std::make_unique<ClastParamTilingPB>());
	pm->register_pass_builder(ParamContextPB::get_id(), std::make_unique<ParamContextPB>());
	pm->register_pass_builder(MatchCriteriaPB::get_id(), std::make_unique<MatchCriteriaPB>());
	pm->register_pass_builder(ClastCustomVecPragmaPB::get_id(), std::make_unique<ClastCustomVecPragmaPB>());
	pm->register_pass_builder(OslDumpPB::get_id(), std::make_unique<OslDumpPB>());
	pm->register_pass_builder(TpzTilingPB::get_id(), std::make_unique<TpzTilingPB>());
	pm->register_pass_builder(SkewPB::get_id(), std::make_unique<SkewPB>());

	return pm;
}

void PassManagerBuilder::register_pass_builder(std::string uuid, std::unique_ptr<IPassBuilder> pb) {
	// Register the pass builder
	builders_[uuid] = std::move(pb);
}

std::unique_ptr<pesto::PassManager> PassManagerBuilder::build(std::string path) {
	logger_->info("Building pass manager from {}", path.c_str());
	logger_->info("Number of builders registered: {}", builders_.size());

	// Parse the JSON file and build the pass manager
	std::ifstream file(path);

	if (!file.is_open()) {
		logger_->error("Could not open file {}", path.c_str());
		return nullptr;
	}

	Json j;
	try {
		file >> j;
	} catch (Json::parse_error &e) {
		logger_->error("Could not parse JSON file {}", path.c_str());
		return nullptr;
	}

	file.close();

	std::unique_ptr<PassManager> pm = std::make_unique<PassManager>();

	try {
		if (!j.is_object()) {
			throw std::invalid_argument("The configuration must be a JSON object with a 'passes' array");
		}
		for (auto &[key, val] : j.items()) {
			(void)val;
			if (key != "passes") {
				throw std::invalid_argument("Unknown top-level configuration key '" + key +
											"' (only 'passes' is allowed)");
			}
		}
		if (!j.at("passes").is_array()) {
			throw std::invalid_argument("Configuration field 'passes' must be an array");
		}
		for (const auto &json_pass : j.at("passes")) {
			auto pass = this->build_pass(json_pass);
			if (pass) {
				pm->add_pass(std::move(pass));
			}
		}
	} catch (const Json::out_of_range &e) {
		logger_->error("JSON key error {}", e.what());
		return nullptr;
	}

	return pm;
}

bool PassManagerBuilder::has_pass_builder(std::string uuid) {
	// Check if a pass builder is registered with the given uuid
	return builders_.find(uuid) != builders_.end();
}

std::unique_ptr<pesto::pass::IPass> PassManagerBuilder::build_pass(const Json &j) {
	// Build a pass from a JSON object
	if (!j.is_object() || !j.contains("uuid") || !j["uuid"].is_string()) {
		throw std::invalid_argument("Each pass must be a JSON object with a string 'uuid' field");
	}
	std::string uuid = j["uuid"];
	auto builder = this->get_pass_builder(uuid);
	if (!builder.has_value()) {
		std::vector<std::string> ids;
		for (auto &[id, pb] : builders_) {
			(void)pb;
			ids.push_back(id);
		}
		std::sort(ids.begin(), ids.end());
		std::string known;
		for (auto &id : ids) {
			known += (known.empty() ? "" : ", ") + id;
		}
		throw std::invalid_argument("Unknown pass uuid '" + uuid + "' (known: " + known + ")");
	}

	std::unique_ptr<pesto::pass::IPass> pass = builder->get().build(*this, j);

	if (!pass) {
		logger_->error("Pass builder with uuid {} failed to build the pass", uuid.c_str());
		throw std::runtime_error("Pass builder failed to build the pass");
	}

	logger_->info("Pass '{}' built", uuid.c_str());

	return pass;
}

std::optional<std::reference_wrapper<IPassBuilder>> PassManagerBuilder::get_pass_builder(std::string uuid) {
	auto it = builders_.find(uuid);
	if (it != builders_.end()) {
		return std::ref(*it->second);
	}
	return std::nullopt;
}
