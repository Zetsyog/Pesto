/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include "pipeline/IPassBuilder.hpp"

#include <memory>

namespace pesto::pipeline {

class ToOpenScopPB : public IPassBuilder {
  public:
	static const std::string &get_id() {
		static const std::string kUuid = "to-openscop";
		return kUuid;
	};

	ToOpenScopPB();
	~ToOpenScopPB() override;

	std::unique_ptr<pesto::pass::IPass> build(PassManagerBuilder &builder, const Json &j) override;
};

} // namespace pesto::pipeline
