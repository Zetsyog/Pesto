/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/PassManager.hpp>
#include <pesto/log/logging.hpp>

using namespace pesto;

PassManager::PassManager() {
	logger_ = log::get_logger("pass-manager");
}

PassManager::~PassManager() {}

Bundle PassManager::run(Bundle &&bundle) {
	if (bundle.empty()) {
		logger_->warn("PassManager: empty bundle, skipping optimization passes");
		return std::move(bundle);
	}

	Bundle current = std::move(bundle);
	for (const auto &pass : this->pass_list_) {
		if (current.empty()) {
			logger_->warn("PassManager: empty bundle after pass '{}', skipping remaining passes",
						  pass->get_name().c_str());
			return current;
		}
		const auto accepted_i_rs = pass->input_ir();
		if (accepted_i_rs.find(current.get_ir()->id()) == accepted_i_rs.end()) {
			logger_->error("Pass '{}' cannot be applied to IR '{}'", pass->get_name().c_str(),
						   current.get_ir()->id().c_str());
			throw std::runtime_error("PassManager: incompatible pass and IR");
		}
		logger_->info("Applying pass '{}'", pass->get_name().c_str());
		current = pass->apply(std::move(current));
	}
	return current;
}

void PassManager::add_pass(std::unique_ptr<pass::IPass> pass) {
	if (!pass) {
		throw std::invalid_argument("PassManager: cannot add a null pass");
	}
	this->pass_list_.push_back(std::move(pass));
}
