/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/PassManager.hpp>
#include <pesto/ir/IslIR.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/log/logging.hpp>

#include <stdexcept>
#include <string>

using namespace pesto;

PassManager::PassManager() {
	logger_ = log::get_logger("pass-manager");
}

PassManager::~PassManager() = default;

Bundle PassManager::run(Bundle &&bundle) {
	if (bundle.empty()) {
		logger_->warn("PassManager: empty bundle, skipping optimization passes");
		return std::move(bundle);
	}

	Bundle current = std::move(bundle);
	for (const auto &pass : this->pass_list_) {
		if (current.empty()) {
			logger_->warn("PassManager: empty bundle after pass '{}', skipping remaining passes", pass->name());
			return current;
		}
		const auto accepted = pass->input_irs();
		if (accepted.find(current.ir_id()) == accepted.end()) {
			throw std::runtime_error("PassManager: pass '" + std::string(pass->name()) + "' cannot be applied to IR '" +
									 std::string(current.ir_id()) + "'");
		}
		logger_->info("Applying pass '{}'", pass->name());
		current = pass->apply(std::move(current));
	}
	return current;
}

void PassManager::add_pass(std::unique_ptr<pass::IPass> pass) {
	if (!pass) {
		throw std::invalid_argument("PassManager: cannot add a null pass");
	}
	if (!this->pass_list_.empty()) {
		const pass::IPass &previous = *this->pass_list_.back();
		const auto produced = previous.output_ir();
		const auto accepted = pass->input_irs();
		if (produced && accepted.find(*produced) == accepted.end()) {
			std::string hint;
			if (*produced == pesto::ir::OpenScopIR::kId && accepted.contains(pesto::ir::IslIR::kId))
				hint = ": insert a 'to-isl' pass between them";
			else if (*produced == pesto::ir::IslIR::kId && accepted.contains(pesto::ir::OpenScopIR::kId))
				hint = ": insert a 'to-openscop' pass between them";
			throw std::invalid_argument("PassManager: pass '" + std::string(pass->name()) + "' cannot follow '" +
										std::string(previous.name()) + "', which produces IR '" +
										std::string(*produced) + "'" + hint);
		}
	}
	this->pass_list_.push_back(std::move(pass));
}
