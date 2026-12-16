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

class ParamContextPB : public IPassBuilder {
  public:
	static const std::string &get_id() {
		static const std::string kUuid = "param-context";
		return kUuid;
	};

	ParamContextPB();
	virtual ~ParamContextPB();

	virtual std::unique_ptr<pesto::pass::IPass> build(PassManagerBuilder &builder, const Json &j);
};

} // namespace pesto::pipeline
