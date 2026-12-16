/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include <pesto/Bundle.hpp>
#include <pesto/log/logging.hpp>

namespace pesto {

namespace pass {

/**
 * Base interface of a pass: a transformation of a Bundle, run by a PassManager.
 *
 * Contract, for the passes of libpesto and expected from custom passes:
 * - A pass object can be applied to any number of bundles, one after the other, and gives the
 *   same result as a fresh object each time: apply() keeps no state between calls. State that
 *   must follow a program through the pipeline belongs to the bundle's metadata.
 * - apply() never changes the pass's options.
 * - A pass object is not thread-safe: do not call apply() on one object from two threads.
 * - A pass must have a name, used for logging.
 */
class IPass {
  public:
	explicit IPass(std::string name);
	virtual ~IPass();

	/** Applies the pass to `bundle` and returns it, changed or not. */
	virtual Bundle apply(Bundle &&bundle) = 0;

	/** The ids (IR kId) of the IRs the pass accepts. The PassManager checks it before apply(). */
	virtual std::set<std::string_view> input_irs() const = 0;

	/**
	 * The id of the IR apply() returns, or std::nullopt when it cannot be known in advance or the
	 * pass leaves no IR. PassManager::add_pass() checks it against the next pass's input_irs().
	 */
	virtual std::optional<std::string_view> output_ir() const = 0;

	/** The name of the pass, used for logging. */
	std::string_view name() const {
		return name_;
	}

  protected:
	std::string name_;
	std::shared_ptr<spdlog::logger> logger_;
};

} // namespace pass

} // namespace pesto
