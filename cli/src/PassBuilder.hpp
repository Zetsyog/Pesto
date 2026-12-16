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

using Json = nlohmann::json;

namespace pesto {

namespace builder {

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
	 * @brief Creates a new pass manager from json context
	 * @return A pointer to the newly created pass manager
	 */
	std::unique_ptr<PassManager> build(std::string file);

	static std::unique_ptr<PassManagerBuilder> create_default();

	/**
	 * @brief Get the pass builder corresponding to the given uuid
	 * @param uuid the uuid of the pass builder
	 * @return A pointer to the pass builder
	 */
	std::optional<std::reference_wrapper<pesto::builder::IPassBuilder>> get_pass_builder(std::string uuid);

  private:
	std::unordered_map<std::string, std::unique_ptr<pesto::builder::IPassBuilder>> builders_;
	std::shared_ptr<spdlog::logger> logger_;
};

} // namespace builder

} // namespace pesto
