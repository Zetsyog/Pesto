/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

namespace pesto::metadata {

/** Where the scop is in its C source file, as clan reports it: what emit_source() replaces. */
struct SourceRegion {
	/** The first line of the scop: the line after `#pragma scop`. */
	int line_start = 0;
	/** The `#pragma endscop` line. */
	int line_end = 0;
	/** The indentation of the scop, in spaces. */
	int indent = 0;
};

} // namespace pesto::metadata
