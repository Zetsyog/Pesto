/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <string>
#include <vector>

#include <spdlog/spdlog.h>

/**
 * The loggers of libpesto.
 *
 * pesto keeps its loggers to itself: they are not in spdlog's registry, and nothing here changes
 * spdlog's global level or the loggers of the program that embeds pesto. By default every pesto
 * logger writes to one colored stderr sink, at level info.
 */
namespace pesto::log {

/** The sinks every pesto logger writes to. */
const std::vector<spdlog::sink_ptr> &sinks();

/**
 * Replaces the sinks of every pesto logger, existing or future: for instance, to send pesto's
 * messages to the embedding program's own sinks. The new sinks keep their own pattern and level.
 */
void set_sinks(std::vector<spdlog::sink_ptr> sinks);

/** The pesto logger called `name`, created on the first call. */
std::shared_ptr<spdlog::logger> get_logger(const std::string &name);

/**
 * Sets the level of every pesto logger, existing or future, and of the current sinks. It can be
 * called before any logger exists.
 */
void set_level(spdlog::level::level_enum level);

/** Sets the format of the current sinks (spdlog pattern syntax). */
void set_pattern(const std::string &pattern);

} // namespace pesto::log
