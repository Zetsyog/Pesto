/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "passbuilder/GenClastPB.hpp"
#include "passbuilder/ParamConstraintJson.hpp"
#include <pesto/pass/GenClastPass.hpp>

using namespace pesto::builder;

GenClastPB::GenClastPB() {
	logger_ = log::get_logger("pb/gen-clast");
}

GenClastPB::~GenClastPB() {}

std::unique_ptr<pesto::pass::IPass> GenClastPB::build(PassManagerBuilder &builder, const Json &j) {
	(void)builder;

	pass::GenClastPass::Options options;
	this->configure(options, j);
	return std::make_unique<pass::GenClastPass>(std::move(options));
}

void GenClastPB::configure(pass::GenClastPass::Options &options, const Json &j) {
	auto *opts = &options;

	for (auto &[key, val] : j.items()) {
		// ignore uuid
		if (key == "uuid") {
			continue;
		}
		if (key == "optLastLevel") {
			if (val.is_number_integer()) {
				opts->opt_last_level = val.get<int>();
				continue;
			}
			if (val.is_array()) {
				val.get_to(opts->stmt_opt_last_levels);
				continue;
			}
			if (val.is_object()) {
				for (auto &[stmt, level] : val.items()) {
					if (!level.is_number_integer()) {
						logger_->error("optLastLevel values must be integers.");
						throw std::invalid_argument("optLastLevel values must be integers");
					}
					int parsed_stmt_id;
					try {
						parsed_stmt_id = std::stoi(stmt);
					} catch (const std::exception &e) {
						logger_->error("optLastLevel keys must be statement ids (integers).");
						throw std::invalid_argument("optLastLevel keys must be statement ids (integers)");
					}
					if (parsed_stmt_id <= 0) {
						logger_->error("optLastLevel statement ids must be positive.");
						throw std::invalid_argument("optLastLevel statement ids must be positive");
					}
					unsigned long stmt_id = (unsigned long)parsed_stmt_id;
					if (stmt_id >= opts->stmt_opt_last_levels.size()) {
						opts->stmt_opt_last_levels.resize(stmt_id, -1);
					}
					opts->stmt_opt_last_levels[stmt_id - 1] = level.get<int>();
				}
				continue;
			}
			logger_->error("{} must be an integer, an object or an array.", key.c_str());
			throw std::invalid_argument(key + "  must be an integer, an object or an array");
		}
		if (key == "optFirstLevel") {
			if (val.is_number_integer()) {
				opts->opt_first_level = val.get<int>();
				continue;
			}
			if (val.is_array()) {
				val.get_to(opts->stmt_opt_first_levels);
				continue;
			}
			if (val.is_object()) {
				for (auto &[stmt, level] : val.items()) {
					if (!level.is_number_integer()) {
						logger_->error("optFirstLevel values must be integers.");
						throw std::invalid_argument("optFirstLevel values must be integers");
					}
					int parsed_stmt_id;
					try {
						parsed_stmt_id = std::stoi(stmt);
					} catch (const std::exception &e) {
						logger_->error("optFirstLevel keys must be statement ids (integers).");
						throw std::invalid_argument("optFirstLevel keys must be statement ids (integers)");
					}
					if (parsed_stmt_id <= 0) {
						logger_->error("optFirstLevel statement ids must be positive.");
						throw std::invalid_argument("optFirstLevel statement ids must be positive");
					}
					unsigned long stmt_id = (unsigned long)parsed_stmt_id;
					if (stmt_id >= opts->stmt_opt_first_levels.size()) {
						opts->stmt_opt_first_levels.resize(stmt_id, -1);
					}
					opts->stmt_opt_first_levels[stmt_id - 1] = level.get<int>();
				}
				continue;
			}
			logger_->error("{} must be an integer, an object or an array.", key.c_str());
			throw std::invalid_argument(key + "  must be an integer, an object or an array");
		}
		if (key == "stopLevel") {
			if (!val.is_number_integer()) {
				logger_->error("{} must be an integer.", key.c_str());
				throw std::invalid_argument(key + " must be an integer");
			}
			opts->stop_level = val.get<int>();
			continue;
		}
		if (key == "simpleHulls") {
			if (!val.is_boolean()) {
				logger_->error("{} must be a boolean.", key.c_str());
				throw std::invalid_argument(key + " must be a boolean");
			}
			opts->should_compute_simple_hulls = val.get<bool>();
			continue;
		}
		if (key == "firstUnrollDimension") {
			if (!val.is_number_integer()) {
				logger_->error("{} must be an integer.", key.c_str());
				throw std::invalid_argument(key + " must be an integer");
			}
			opts->first_unroll_dimension = val.get<int>();
			continue;
		}
		if (key == "backtrack") {
			if (!val.is_boolean()) {
				logger_->error("{} must be a boolean.", key.c_str());
				throw std::invalid_argument(key + " must be a boolean");
			}
			opts->should_backtrack = val.get<bool>();
			continue;
		}
		if (key == "convexHull") {
			if (!val.is_string() || (val.get<std::string>() != "fm" && val.get<std::string>() != "wrap")) {
				logger_->error("{} must be \"fm\" or \"wrap\".", key.c_str());
				throw std::invalid_argument(key + " must be \"fm\" or \"wrap\"");
			}
			opts->should_use_convex_hull_fm = val.get<std::string>() == "fm";
			continue;
		}
		if (key == "codegenContext") {
			opts->codegen_context = parse_param_constraint(val, key, *logger_);
			continue;
		}
		if (key == "spreadEqualities") {
			if (!val.is_boolean()) {
				logger_->error("{} must be a boolean.", key.c_str());
				throw std::invalid_argument(key + " must be a boolean");
			}
			opts->should_spread_equalities = val.get<bool>();
			continue;
		}

		config_error(j.contains("uuid") && j["uuid"].is_string() ? j["uuid"].get<std::string>() : get_id(),
					 "unknown option '" + key + "'");
	}
}
