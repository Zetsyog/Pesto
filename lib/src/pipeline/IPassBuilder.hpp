/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <initializer_list>
#include <memory>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include <pesto/PassManager.hpp>
#include <pesto/log/logging.hpp>

namespace pesto::pipeline {

using Json = nlohmann::json;

class PassManagerBuilder;

/**
 * Interface for a pass builder
 * This object is responsible for building a pass from a json object
 * Each pass builder must have a unique identifier that will be used to identify
 * it in the json configuration file
 */
class IPassBuilder {
  public:
	IPassBuilder();
	virtual ~IPassBuilder();

	/**
	 * @brief Creates a new pass from json context
	 * @param builder the pass manager builder
	 * @param j the json object containing the pass configuration
	 * @return A pointer to the newly created pass
	 */
	virtual std::unique_ptr<pesto::pass::IPass> build(PassManagerBuilder &builder, const Json &j) = 0;

  protected:
	std::shared_ptr<spdlog::logger> logger_;

	// Configuration validation. Every error names the pass and the option and
	// throws std::invalid_argument: a configuration is either fully understood
	// or rejected, never partly ignored.

	/** Logs and throws "pass '<uuid>': <msg>". */
	[[noreturn]] void config_error(const std::string &uuid, const std::string &msg) const;
	/** Rejects any key of `j` that is not "uuid" or one of `known`. */
	void check_keys(const std::string &uuid, const Json &j, std::initializer_list<const char *> known) const;
	bool get_bool(const std::string &uuid, const std::string &key, const Json &val) const;
	int get_int(const std::string &uuid, const std::string &key, const Json &val) const;
	std::string get_string(const std::string &uuid, const std::string &key, const Json &val) const;
	/** A string that must be one of `allowed`. */
	std::string get_enum(const std::string &uuid, const std::string &key, const Json &val,
						 std::initializer_list<const char *> allowed) const;
};
} // namespace pesto::pipeline
