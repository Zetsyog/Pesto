/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include <isl/schedule.h>
#include <isl/union_map.h>

#include <osl/scop.h>

#include <pesto/ir/OslIsl.hpp>

/*
 * The schedule tree of the isl IR, and its contract (doc/schedule-contract.md): building it from
 * OpenScop scatterings, marking its bands, flattening it back, checking it.
 */
namespace pesto::ir::detail {

/** The names of the marks above a tile band and above its point band. */
inline constexpr std::string_view kTileMark = "tile";
inline constexpr std::string_view kPointMark = "point";

/**
 * Folds the tile dims of each statement's domain into its scattering: a domain dim that is a
 * floor function of the others (`fk0 = floor(t/32)`, the tile iterators Pluto adds), that the
 * statement's body does not name. The statement then iterates over its own dims only, and its
 * scattering gives the same order. Returns the number of dims folded.
 */
int fold_tile_dims(IslScop &scop, const osl_scop *source);

/**
 * The schedule tree of the scatterings of `scop`, per the contract: a domain node, a context
 * node, sequences for the scalar dims, bands for the others, split into permutable bands, with
 * coincident members and tile/point marks, from `dependences`. Throws ConversionError when a
 * scattering is not a function of its domain.
 */
__isl_give isl_schedule *build_schedule_tree(const IslScop &scop, __isl_keep isl_union_map *dependences);

/** A parallel loop of the flat schedule: a scattering dim, and the statements it covers. */
struct ParallelLoop {
	std::size_t dim;
	std::vector<std::size_t> statements;
};

/**
 * The outermost coincident member of each band that is not below another parallel loop, as dims
 * of isl_schedule_get_map(`schedule`): a band member counts one dim, a sequence node one.
 */
std::vector<ParallelLoop> parallel_loops(__isl_keep isl_schedule *schedule);

/** What in `schedule` breaks the contract, one message each: none means it holds. */
std::vector<std::string> check_contract(const IslScop &scop, __isl_keep isl_schedule *schedule,
										__isl_keep isl_union_map *dependences);

} // namespace pesto::ir::detail
