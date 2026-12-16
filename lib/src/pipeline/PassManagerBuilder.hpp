/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

#include <pesto/PassManager.hpp>

#include "pipeline/IPassBuilder.hpp"

namespace pesto::pipeline {

/**
 * A pass manager builder
 * This object is responsible for building a pass manager from a json object
 * Pass builders must be registered so that the pass manager builder can
 * delegate the building of each pass to the corresponding pass builder
 */
class PassManagerBuilder {
  public:
	PassManagerBuilder();
	virtual ~PassManagerBuilder();

	/**
	 * @brief check if a pass builder is registered with the given uuid
	 * @param uuid the uuid of the pass builder
	 * @return true if the pass builder is registered, false otherwise
	 */
	bool has_pass_builder(std::string uuid);

	/**
	 * @brief Creates a new pass from json context
	 * The json object MUST have at least a "uuid" field that will be used to
	 * identify the pass builder
	 * @param j the json object containing the pass configuration
	 *
	 * @return A pointer to the newly created pass
	 * @throw std::runtime_error if the pass uuid does not match any registered
	 * pass builder
	 */
	std::unique_ptr<pesto::pass::IPass> build_pass(const Json &j);

	/**
	 * @brief register a pass builder
	 * @param pb a pointer to the pass builder
	 */
	void register_pass_builder(std::string uuid, std::unique_ptr<IPassBuilder> pb);

	/**
	 * Builds a PassManager from a parsed pipeline configuration (format: doc/passes.md).
	 * Throws std::invalid_argument when the configuration is invalid.
	 */
	PassManager build(const Json &j);

	static std::unique_ptr<PassManagerBuilder> create_default();

	/**
	 * @brief Get the pass builder corresponding to the given uuid
	 * @param uuid the uuid of the pass builder
	 * @return A pointer to the pass builder
	 */
	std::optional<std::reference_wrapper<pesto::pipeline::IPassBuilder>> get_pass_builder(std::string uuid);

  private:
	std::unordered_map<std::string, std::unique_ptr<pesto::pipeline::IPassBuilder>> builders_;
	std::shared_ptr<spdlog::logger> logger_;
};

} // namespace pesto::pipeline
