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

class CloogCodegenPB : public IPassBuilder {
  public:
	static const std::string &get_id() {
		static const std::string kUuid = "codegen-cloog";
		return kUuid;
	};

	CloogCodegenPB();
	virtual ~CloogCodegenPB();

	virtual std::unique_ptr<pesto::pass::IPass> build(PassManagerBuilder &builder, const Json &j);
};

} // namespace pesto::pipeline
