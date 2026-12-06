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

	checkKeys(getID(), j, {"transform", "substitute"});
	if (!j.contains("transform") || !j["transform"].is_array()) {
		configError(getID(), "option 'transform' is required and must be an array of strings");
	}
	std::vector<std::string> lines;
	for (const auto &line : j["transform"])
		lines.push_back(getString(getID(), "transform", line));
	try {
		pass->setTransform(lines);
	} catch (const std::runtime_error &e) {
		configError(getID(), e.what());
	}

	if (j.contains("substitute")) {
		const json &subs = j["substitute"];
		if (!subs.is_array()) {
			configError(getID(), "option 'substitute' must be an array with one object per statement");
		}
		std::vector<SkewPass::Substitution> all;
		for (const auto &entry : subs) {
			if (!entry.is_object()) {
				configError(getID(), "each entry of 'substitute' must be an object, iterator -> expression");
			}
			SkewPass::Substitution s;
			for (const auto &[iter, expr] : entry.items()) {
				std::string value = getString(getID(), "substitute", expr);
				try {
					s[iter] = pesto::pass::SkewTransform::parseLine(iter + " = " + value);
				} catch (const std::runtime_error &e) {
					configError(getID(), e.what());
				}
			}
			all.push_back(std::move(s));
		}
		pass->setSubstitutions(std::move(all));
	}
	return pass;
}
