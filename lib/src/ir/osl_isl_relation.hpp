/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <isl/ctx.h>
#include <isl/map.h>
#include <isl/set.h>
#include <isl/space.h>
#include <isl/val.h>

#include <osl/int.h>
#include <osl/relation.h>

/*
 * One OpenScop relation <-> one isl object, exactly. The relation-level layer of OslIsl.hpp.
 *
 * An OpenScop relation is a union of parts. Each part has the columns
 *   [e/i | output dims | input dims | local dims | parameters | constant]
 * where e/i is 0 for an equality (row = 0) and 1 for an inequality (row >= 0). Local dims are
 * existentially quantified, and may differ from part to part. A part maps to an isl basic map with
 * the same constraints, its local dims as existentials; isl divs map back to local dims.
 *
 * All functions throw pesto::ir::ConversionError on failure, and take their __isl_take arguments
 * even then.
 */
namespace pesto::ir::detail {

/** `value`, an osl integer of `precision`, as an isl value. */
__isl_give isl_val *osl_int_to_val(isl_ctx *ctx, int precision, const osl_int_t &value);

/**
 * Stores the integer `value` into `target`, an initialized osl integer of `precision`. Throws when
 * `value` does not fit (single and double precision hold a C `long` and `long long`).
 */
void val_to_osl_int(__isl_keep isl_val *value, int precision, osl_int_t *target);

/**
 * The map of `relation` in `space`: input, output and parameter dims of `space` must match those of
 * every part of `relation`. Tuple names and dim names come from `space`.
 */
__isl_give isl_map *relation_to_map(const osl_relation *relation, __isl_take isl_space *space);

/** The set of `relation` (no input dims) in the set space `space`. */
__isl_give isl_set *relation_to_set(const osl_relation *relation, __isl_take isl_space *space);

/** The parameter set of `relation` (no input or output dims) in the parameter space `space`. */
__isl_give isl_set *relation_to_params(const osl_relation *relation, __isl_take isl_space *space);

/**
 * A new relation of `type` and `precision` with one part per basic map of `map`, its divs as local
 * dims. An empty map gives one part with the constraint -1 >= 0. The caller frees the result.
 */
osl_relation_p map_to_relation(__isl_keep isl_map *map, int type, int precision);

/** As map_to_relation(), for a set: its dims are the output dims. */
osl_relation_p set_to_relation(__isl_keep isl_set *set, int type, int precision);

/** As map_to_relation(), for a parameter set: no input or output dims. */
osl_relation_p params_to_relation(__isl_keep isl_set *params, int type, int precision);

} // namespace pesto::ir::detail
