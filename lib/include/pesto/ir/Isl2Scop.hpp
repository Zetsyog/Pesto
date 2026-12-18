/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <isl/ctx.h>
#include <isl/schedule.h>

#include <osl/osl.h>

namespace pesto::ir {

/** Writes isl results back into an OpenScop scop. Holds no state. */
class Isl2Scop {
  public:
	/**
	 * Replaces the scattering of each statement of `scop` by its map in `schedule` (statement i
	 * named `S_<i>`, as Scop2Isl names them). `schedule` is only read: the caller keeps it.
	 */
	void apply_schedule(osl_scop_p scop, __isl_keep isl_schedule *schedule);
};

} // namespace pesto::ir
