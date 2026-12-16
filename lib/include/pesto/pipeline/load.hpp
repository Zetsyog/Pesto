/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <filesystem>
#include <string_view>

#include <pesto/PassManager.hpp>

namespace pesto::pipeline {

/**
 * Builds the pipeline of a JSON configuration file: the same format, passes and options as the
 * pesto command line (doc/passes.md).
 *
 * Throws std::runtime_error when the file cannot be read, and std::invalid_argument when it is
 * not valid JSON or not a valid pipeline (unknown pass, unknown or ill-typed option, passes whose
 * IRs do not chain).
 */
PassManager load_pipeline(const std::filesystem::path &json_file);

/** load_pipeline() on the text of a configuration. */
PassManager load_pipeline_from_string(std::string_view json);

} // namespace pesto::pipeline
