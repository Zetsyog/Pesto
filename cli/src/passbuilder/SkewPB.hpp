/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */
#pragma once
#include "PassBuilder.hpp"
#include <memory>
#include <string>

namespace pesto {

namespace builder {

class SkewPB : public IPassBuilder {
  public:
	static const std::string &get_id() {
		static const std::string kUuid = "skew";
		return kUuid;
	};

	SkewPB();
	virtual ~SkewPB();

	virtual std::unique_ptr<pesto::pass::IPass> build(PassManagerBuilder &builder, const Json &j);
};

} // namespace builder

} // namespace pesto
