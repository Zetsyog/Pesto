/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <string_view>

namespace pesto::ir {

/**
 * Base interface of the program representations a Bundle carries.
 *
 * Each concrete IR has a `static constexpr std::string_view kId`, unique among IRs, and returns
 * it from id(). Bundle::ir<T>() and the PassManager compare these ids.
 */
class IR {
  public:
	virtual ~IR() = default;

	/** The id of the concrete IR: its kId. */
	virtual std::string_view id() const = 0;
};

} // namespace pesto::ir
