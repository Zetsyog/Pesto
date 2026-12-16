/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include "PassBuilder.hpp"

namespace pesto {

namespace builder {

class MatchCriteriaPB : public IPassBuilder {
  public:
	static const std::string &get_id() {
		static const std::string kUuid = "match";
		return kUuid;
	};

	MatchCriteriaPB();
	virtual ~MatchCriteriaPB();

	virtual std::unique_ptr<pesto::pass::IPass> build(PassManagerBuilder &builder, const Json &j);
};

} // namespace builder

} // namespace pesto
