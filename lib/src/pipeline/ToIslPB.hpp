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

class ToIslPB : public IPassBuilder {
  public:
	static const std::string &get_id() {
		static const std::string kUuid = "to-isl";
		return kUuid;
	};

	ToIslPB();
	~ToIslPB() override;

	std::unique_ptr<pesto::pass::IPass> build(PassManagerBuilder &builder, const Json &j) override;
};

} // namespace pesto::pipeline
