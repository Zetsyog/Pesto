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

class ParamTilingPB : public IPassBuilder {
  public:
	static const std::string &get_id() {
		static const std::string kUuid = "param-tiling";
		return kUuid;
	};

	ParamTilingPB();
	virtual ~ParamTilingPB();

	virtual std::unique_ptr<pesto::pass::IPass> build(PassManagerBuilder &builder, const Json &j);
};

} // namespace pesto::pipeline
