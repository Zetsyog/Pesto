/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

#include <pesto/Bundle.hpp>
#include <pesto/metadata/FileInfo.hpp>

namespace pesto::pass {

/**
 * The path of a file that a pass writes next to the output: `<output dir>/<output stem>.<suffix>`,
 * where `<output dir>` is "." when the output has no directory. Throws std::invalid_argument when
 * the bundle has no metadata::FileInfo: a pass never writes to the current directory on its own.
 */
inline std::filesystem::path side_file_path(const Bundle &bundle, std::string_view suffix, std::string_view pass_name) {
	if (!bundle.metadata.has<metadata::FileInfo>()) {
		throw std::invalid_argument(std::string(pass_name) +
									": writing a header needs the output path, set metadata::FileInfo (read_source() "
									"does)");
	}
	const auto &output = bundle.metadata.get<metadata::FileInfo>().output;
	const std::filesystem::path dir = output.has_parent_path() ? output.parent_path() : std::filesystem::path(".");
	return dir / (output.stem().string() + "." + std::string(suffix));
}

} // namespace pesto::pass
