/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include "PassBuilder.hpp"

#include <pesto/pass/GenClastPass.hpp>

#include <memory>
#include <string>

namespace pesto {

namespace builder {

class GenClastPB : public IPassBuilder {
  public:
	static const std::string &get_id() {
		static const std::string kUuid = "codegen-clast";
		return kUuid;
	};

	GenClastPB();
	virtual ~GenClastPB();

	virtual std::unique_ptr<pesto::pass::IPass> build(PassManagerBuilder &builder, const Json &j);

	/**
	 * Applies the options of j on an existing pass. Options absent from j keep
	 * their current value, so passes embedding a GenClastPass can preset it.
	 */
	void configure(pesto::pass::GenClastPass::Options &options, const Json &j);
};

} // namespace builder

} // namespace pesto
