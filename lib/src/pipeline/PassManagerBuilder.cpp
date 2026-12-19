/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

#include "pipeline/CloogCodegenPB.hpp"
#include "pipeline/CustomVecPragmaPB.hpp"
#include "pipeline/DumpOslPB.hpp"
#include "pipeline/GenClastPB.hpp"
#include "pipeline/MatchCriteriaPB.hpp"
#include "pipeline/ParamContextPB.hpp"
#include "pipeline/ParamTilingPB.hpp"
#include "pipeline/PassManagerBuilder.hpp"
#include "pipeline/PlutoPB.hpp"
#include "pipeline/SkewPB.hpp"
#include "pipeline/ToIslPB.hpp"
#include "pipeline/ToOpenScopPB.hpp"
#include "pipeline/TpzTilingPB.hpp"

using namespace pesto::pipeline;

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
	pm->register_pass_builder(ParamTilingPB::get_id(), std::make_unique<ParamTilingPB>());
	pm->register_pass_builder(ParamContextPB::get_id(), std::make_unique<ParamContextPB>());
	pm->register_pass_builder(MatchCriteriaPB::get_id(), std::make_unique<MatchCriteriaPB>());
	pm->register_pass_builder(CustomVecPragmaPB::get_id(), std::make_unique<CustomVecPragmaPB>());
	pm->register_pass_builder(DumpOslPB::get_id(), std::make_unique<DumpOslPB>());
	pm->register_pass_builder(TpzTilingPB::get_id(), std::make_unique<TpzTilingPB>());
	pm->register_pass_builder(SkewPB::get_id(), std::make_unique<SkewPB>());
	pm->register_pass_builder(ToIslPB::get_id(), std::make_unique<ToIslPB>());
	pm->register_pass_builder(ToOpenScopPB::get_id(), std::make_unique<ToOpenScopPB>());

	return pm;
}

void PassManagerBuilder::register_pass_builder(std::string uuid, std::unique_ptr<IPassBuilder> pb) {
	// Register the pass builder
	builders_[uuid] = std::move(pb);
}

pesto::PassManager PassManagerBuilder::build(const Json &j) {
	logger_->info("Number of builders registered: {}", builders_.size());

	PassManager pm;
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
			pm.add_pass(this->build_pass(json_pass));
		}
	} catch (const Json::exception &e) {
		throw std::invalid_argument(std::string("Invalid pipeline configuration: ") + e.what());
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
		std::ranges::sort(ids);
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
