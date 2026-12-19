/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <isl/union_map.h>

#include <pesto/ir/OslIsl.hpp>

namespace pesto::ir::detail {

/**
 * `schedule` with every map padded with zero dims to the dim count of the longest, and its range
 * tuples anonymous, so that all statement instances are ordered against each other, as CLooG
 * orders OpenScop scatterings of different lengths.
 */
__isl_give isl_union_map *pad_schedule(__isl_take isl_union_map *schedule);

/**
 * The memory-based dependences of `scop` when run in the order of `schedule` (maps
 * `S_<i>[iterators] -> [...]`): the pairs of instances that touch the same array element, at
 * least one of them writing (write or may-write), the source scheduled before the sink. Instances
 * are within their domains and the context.
 */
__isl_give isl_union_map *memory_dependences(const IslScop &scop, __isl_keep isl_union_map *schedule);

} // namespace pesto::ir::detail
