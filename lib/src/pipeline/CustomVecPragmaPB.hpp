/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include "pipeline/IPassBuilder.hpp"

#include <memory>
#include <string>

namespace pesto::pipeline {

class CustomVecPragmaPB : public IPassBuilder {
  public:
	static const std::string &get_id() {
		static const std::string kUuid = "clast-custom-vec-pragma";
		return kUuid;
	};

	CustomVecPragmaPB();
	virtual ~CustomVecPragmaPB();

	virtual std::unique_ptr<pesto::pass::IPass> build(PassManagerBuilder &builder, const Json &j);
};

} // namespace pesto::pipeline
