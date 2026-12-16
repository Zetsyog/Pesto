/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <set>
#include <string>

namespace pesto::metadata {

class VarDecl {
  public:
	std::string type_name = "long int";

	void add_var(const std::string &var) {
		this->vars_.insert(var);
	}

	const std::set<std::string> &vars() const {
		return this->vars_;
	}

  private:
	std::set<std::string> vars_;
};

} // namespace pesto::metadata
