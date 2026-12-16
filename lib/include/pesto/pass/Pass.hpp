/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <set>
#include <string>

#include <pluto/pluto.h>

#include <pesto/Bundle.hpp>
#include <pesto/log/logging.hpp>

namespace pesto {

namespace pass {

/**
 * Base interface for a pass that operates on a Program
 * A pass must have a name
 * A pass must implement the run method that will be called on the Program
 * by the PassManager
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
