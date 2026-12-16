/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <filesystem>

namespace pesto::metadata {
struct FileInfo {
	std::filesystem::path input;
	std::filesystem::path output;
};
} // namespace pesto::metadata