/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include "pipeline/IPassBuilder.hpp"
#include <pesto/ParamConstraint.hpp>

#include <limits>
#include <stdexcept>
#include <string>

#include <spdlog/logger.h>

namespace pesto::pipeline {

/**
 * Parses a parameter constraint option:
 *   null               -> no constraint
 *   integer v >= 0     -> every parameter >= v
 *   {"N": 11, ...}     -> per-parameter lower bounds (>= 0), others >= 0
 *   "N > 10 and M > N" -> affine constraint in isl syntax
 */
inline ParamConstraint parse_param_constraint(const Json &val, const std::string &key, spdlog::logger &logger) {
	// Parameters are sizes: a lower bound is a non-negative integer. This also
	// rejects -1, which used to mean "no constraint" (now null).
	auto to_int = [&](const Json &v, const std::string &what) {
		if (!v.is_number_integer()) {
			logger.error("{}: {} must be an integer.", key, what);
			throw std::invalid_argument(key + ": " + what + " must be an integer");
		}
		auto i = v.get<long long>();
		if (i < std::numeric_limits<int>::min() || i > std::numeric_limits<int>::max()) {
			logger.error("{}: {} is out of range.", key, what);
			throw std::invalid_argument(key + ": " + what + " is out of range");
		}
		if (i < 0) {
			logger.error("{}: {} must be a non-negative integer (use null for no constraint).", key, what);
			throw std::invalid_argument(key + ": " + what + " must be a non-negative integer");
		}
		return (int)i;
	};

	if (val.is_null()) {
		return ParamConstraint::none();
	}
	if (val.is_number_integer()) {
		return ParamConstraint(to_int(val, "value"));
	}
	// Build the alternatives in place: moving a temporary Spec trips a GCC
	// -Wmaybe-uninitialized false positive on the variant storage.
	if (val.is_object()) {
		ParamConstraint result;
		auto &bounds = result.spec.emplace<ParamConstraint::PerParam>();
		for (auto &[name, v] : val.items()) {
			bounds[name] = to_int(v, "bound of '" + name + "'");
		}
		return result;
	}
	if (val.is_string()) {
		ParamConstraint result;
		result.spec.emplace<std::string>(val.get<std::string>());
		return result;
	}
	logger.error("{} must be null, an integer, an object of integers or a string.", key);
	throw std::invalid_argument(key + " must be null, an integer, an object of integers or a string");
}

} // namespace pesto::pipeline
