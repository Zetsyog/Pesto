/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include <pesto/Bundle.hpp>
#include <pesto/config.hpp>

namespace pesto {

#if PESTO_HAS_CLAN
/**
 * Reads the scop of a C file with clan, for a source-to-source run ending in emit_source().
 *
 * The bundle holds the scop as an OpenScopIR, a metadata::FileInfo with both paths (passes that
 * write headers name them after `output_c`), and the scop's metadata::SourceRegion. Throws
 * std::runtime_error when the file cannot be read or holds no scop, std::invalid_argument when it
 * holds more than one scop or a scop without statements.
 *
 * Only in a libpesto built with clan (PESTO_HAS_CLAN).
 */
Bundle read_source(const std::filesystem::path &input_c, const std::filesystem::path &output_c);
#endif

struct EmitOptions {
	/**
	 * The C preprocessor, run as `<preprocessor> -E -P` when the generated statements are macros
	 * to expand.
	 */
	std::string preprocessor = "gcc";
	/** When set, run as `<formatter> -i <output>` on the result. A failure is only a warning. */
	std::optional<std::string> formatter;
};

/**
 * Writes the C file of a source-to-source run: the input file of `bundle`'s FileInfo, with its
 * scop (the SourceRegion) replaced by the code the pipeline generated, to the FileInfo output.
 *
 * The pipeline must end with a code generation pass (CloogCodegenPass). Throws
 * std::runtime_error when the bundle lacks the generated code, the FileInfo or the SourceRegion
 * (as for an OpenScop input), or when the preprocessor fails or a file cannot be written. The
 * output file is replaced in one rename: it is never left half-written.
 */
void emit_source(const Bundle &bundle, const EmitOptions &options = {});

} // namespace pesto
