/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <set>
#include <string>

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
	IPass(std::string name);
	virtual ~IPass();

	/**
	 * @brief apply the pass on a Bundle
	 * @param bundle the program to apply the pass on
	 */
	virtual Bundle apply(Bundle &&bundle) = 0;

	/**
	 * @brief get the input IR type
	 * @return the input IR type
	 */
	virtual std::set<std::string> input_ir() const {
		return {};
	}

	/**
	 * @brief get the output IR type
	 * @return the output IR type
	 */
	virtual std::string output_ir() const {
		return "";
	}

	/**
	 * @brief get the name of the pass
	 * Pass name should be unique
	 * It is used for logging and debugging purposes
	 * @return the name of the pass
	 */
	virtual std::string get_name() const {
		return name_;
	}

  protected:
	std::string name_;
	std::shared_ptr<spdlog::logger> logger_;
};

} // namespace pass

} // namespace pesto
