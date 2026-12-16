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

	auto pass = std::make_unique<pass::GenClastPass>();
	this->configure(*pass, j);
	return pass;
}

void GenClastPB::configure(pass::GenClastPass &pass_ref, const Json &j) {
	auto *pass = &pass_ref;

	for (auto &[key, val] : j.items()) {
		// ignore uuid
		if (key == "uuid") {
			continue;
		}
		if (key == "optLastLevel") {
			if (val.is_number_integer()) {
				pass->cloog_l = val.get<int>();
				continue;
			}
			if (val.is_array()) {
				val.get_to(pass->stmt_last_opt_level);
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
					if (stmt_id >= pass->stmt_last_opt_level.size()) {
						pass->stmt_last_opt_level.resize(stmt_id, -1);
					}
					pass->stmt_last_opt_level[stmt_id - 1] = level.get<int>();
				}
				continue;
			}
			logger_->error("{} must be an integer, an object or an array.", key.c_str());
			throw std::invalid_argument(key + "  must be an integer, an object or an array");
		}
		if (key == "optFirstLevel") {
			if (val.is_number_integer()) {
				pass->cloog_f = val.get<int>();
				continue;
			}
			if (val.is_array()) {
				val.get_to(pass->stmt_first_opt_level);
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
					if (stmt_id >= pass->stmt_first_opt_level.size()) {
						pass->stmt_first_opt_level.resize(stmt_id, -1);
					}
					pass->stmt_first_opt_level[stmt_id - 1] = level.get<int>();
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
			pass->cloog_stop = val.get<int>();
			continue;
		}
		if (key == "simpleHulls") {
			if (!val.is_boolean()) {
				logger_->error("{} must be a boolean.", key.c_str());
				throw std::invalid_argument(key + " must be a boolean");
			}
			pass->cloog_sh = val.get<bool>() ? 1 : 0;
			continue;
		}
		if (key == "firstUnrollDimension") {
			if (!val.is_number_integer()) {
				logger_->error("{} must be an integer.", key.c_str());
				throw std::invalid_argument(key + " must be an integer");
			}
			pass->cloog_first_unroll = val.get<int>();
			continue;
		}
		if (key == "backtrack") {
			if (!val.is_boolean()) {
				logger_->error("{} must be a boolean.", key.c_str());
				throw std::invalid_argument(key + " must be a boolean");
			}
			pass->cloog_backtrack = val.get<bool>() ? 1 : 0;
			continue;
		}
		if (key == "convexHull") {
			if (!val.is_string() || (val.get<std::string>() != "fm" && val.get<std::string>() != "wrap")) {
				logger_->error("{} must be \"fm\" or \"wrap\".", key.c_str());
				throw std::invalid_argument(key + " must be \"fm\" or \"wrap\"");
			}
			pass->should_use_convex_hull_fm = val.get<std::string>() == "fm";
			continue;
		}
		if (key == "codegenContext") {
			pass->codegen_context = parse_param_constraint(val, key, *logger_);
			continue;
		}
		if (key == "spreadEqualities") {
			if (!val.is_boolean()) {
				logger_->error("{} must be a boolean.", key.c_str());
				throw std::invalid_argument(key + " must be a boolean");
			}
			pass->cloog_esp = val.get<bool>() ? 1 : 0;
			continue;
		}

		config_error(j.contains("uuid") && j["uuid"].is_string() ? j["uuid"].get<std::string>() : get_id(),
					 "unknown option '" + key + "'");
	}
}
