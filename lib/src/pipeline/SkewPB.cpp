/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "pipeline/SkewPB.hpp"
#include <pesto/pass/SkewPass.hpp>

using namespace pesto::pipeline;

SkewPB::SkewPB() {
	logger_ = log::get_logger("pb/skew");
}

SkewPB::~SkewPB() {}

std::unique_ptr<pesto::pass::IPass> SkewPB::build(PassManagerBuilder &builder, const Json &j) {
	using pesto::pass::SkewPass;

	(void)builder;

	check_keys(get_id(), j, {"transform", "substitute"});
	if (!j.contains("transform") || !j["transform"].is_array()) {
		config_error(get_id(), "option 'transform' is required and must be an array of strings");
	}
	std::vector<std::string> lines;
	for (const auto &line : j["transform"])
		lines.push_back(get_string(get_id(), "transform", line));
	// Built as a return value, never assigned: GCC 16 warns (-Wmaybe-uninitialized, falsely)
	// when an empty std::optional of a vector is assigned or emplaced into.
	auto parse_substitutions = [&]() -> std::optional<std::vector<SkewPass::Substitution>> {
		if (!j.contains("substitute"))
			return std::nullopt;
		const Json &subs = j["substitute"];
		if (!subs.is_array()) {
			config_error(get_id(), "option 'substitute' must be an array with one object per statement");
		}
		std::vector<SkewPass::Substitution> all;
		for (const auto &entry : subs) {
			if (!entry.is_object()) {
				config_error(get_id(), "each entry of 'substitute' must be an object, iterator -> expression");
			}
			SkewPass::Substitution s;
			for (const auto &[iter, expr] : entry.items()) {
				std::string value = get_string(get_id(), "substitute", expr);
				try {
					s[iter] = pesto::pass::SkewTransform::parse_line(iter + " = " + value);
				} catch (const std::runtime_error &e) {
					config_error(get_id(), e.what());
				}
			}
			all.push_back(std::move(s));
		}
		return all;
	};
	SkewPass::Options options{.transform = std::move(lines), .substitutions = parse_substitutions()};

	try {
		return std::make_unique<SkewPass>(std::move(options));
	} catch (const std::runtime_error &e) {
		config_error(get_id(), e.what());
	}
}
