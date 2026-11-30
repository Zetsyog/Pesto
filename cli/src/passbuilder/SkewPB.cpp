/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/pass/SkewPass.hpp>
#include <pesto/passbuilder/SkewPB.hpp>

using namespace pesto::builder;

SkewPB::SkewPB() {
	logger = log::get_logger("pb/skew");
}

SkewPB::~SkewPB() {}

std::unique_ptr<pesto::pass::IPass> SkewPB::build(PassManagerBuilder &builder, const json &j) {
	using pesto::pass::SkewPass;

	(void)builder;

	std::unique_ptr<SkewPass> pass = std::make_unique<SkewPass>();

	checkKeys(getID(), j, {"transform"});
	if (!j.contains("transform") || !j["transform"].is_array()) {
		configError(getID(), "option 'transform' is required and must be an array of strings");
	}
	std::vector<std::string> lines;
	for (const auto &line : j["transform"])
		lines.push_back(getString(getID(), "transform", line));
	pass->setTransform(lines);
	return pass;
}
