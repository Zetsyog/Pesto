/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <vector>

#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

namespace pesto::log {

// Public accessor – returns a reference to the *global* sink container.
const std::vector<spdlog::sink_ptr> &sinks();

// Factory: give a name, get a logger that shares the global sinks.
std::shared_ptr<spdlog::logger> get_logger(const std::string &name);

// Optional helpers to change global configuration at runtime.
// set_level applies to every pesto logger, existing or future; it can be called first thing.
void set_level(spdlog::level::level_enum lvl);
// set_pattern sets the format of every pesto log line (spdlog pattern syntax).
void set_pattern(const std::string &pattern);
} // namespace pesto::log
