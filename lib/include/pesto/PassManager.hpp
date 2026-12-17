/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include <spdlog/spdlog.h>

#include <pesto/pass/Pass.hpp>

namespace pesto {

/**
 * Runs passes on a Bundle, in the order they were added.
 */
class PassManager {
  public:
	PassManager();
	~PassManager();

	PassManager(PassManager &&) noexcept = default;
	PassManager &operator=(PassManager &&) noexcept = default;
	PassManager(const PassManager &) = delete;
	PassManager &operator=(const PassManager &) = delete;

	/**
	 * Applies every pass to `bundle` and returns it. Before each pass, checks that the pass
	 * accepts the bundle's IR, and throws std::runtime_error if not. Stops early, with a warning,
	 * when a pass leaves the bundle empty.
	 */
	Bundle run(Bundle &&bundle);

	/**
	 * Appends `pass`. Throws std::invalid_argument when it is null, or when the previous pass's
	 * output_ir() is known and not one of `pass`'s input_irs().
	 */
	void add_pass(std::unique_ptr<pesto::pass::IPass> pass);

	/** The number of passes. */
	std::size_t size() const {
		return pass_list_.size();
	}
	bool empty() const {
		return pass_list_.empty();
	}

  private:
	std::shared_ptr<spdlog::logger> logger_;
	std::vector<std::unique_ptr<pesto::pass::IPass>> pass_list_;
};

} // namespace pesto
