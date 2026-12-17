/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <isl/ctx.h>
#include <isl/map.h>
#include <isl/space.h>
#include <isl/union_map.h>
#include <isl/union_set.h>

#include <osl/osl.h>

namespace pesto::ir {

/**
 * The isl form of an OpenScop scop: its parameters, context, statement domains, schedules and
 * accesses. Statement i (from 0, in scop order) is named `S_<i>` in the isl objects.
 *
 * Owns the isl objects it builds, freed in its destructor. Not copyable.
 */
class Scop2Isl {
  public:
	/** The isl objects are built in `ctx`, which must outlive this object. */
	explicit Scop2Isl(isl_ctx *ctx);
	~Scop2Isl();

	Scop2Isl(const Scop2Isl &) = delete;
	Scop2Isl &operator=(const Scop2Isl &) = delete;

	/**
	 * Builds the isl objects of `scop`, replacing those of an earlier call. `scop` is only read,
	 * and must outlive this object. Throws std::invalid_argument on a malformed relation.
	 */
	void convert(osl_scop_p scop);

	/** The getters return a copy, owned by the caller (null before convert()). */
	__isl_give isl_space *get_param_space() const;
	__isl_give isl_set *get_context() const;
	__isl_give isl_union_set *get_domains() const;
	__isl_give isl_union_map *get_schedules() const;
	__isl_give isl_union_map *get_reads() const;
	__isl_give isl_union_map *get_writes() const;
	__isl_give isl_union_map *get_may_writes() const;

  private:
	void clear();

	isl_ctx *ctx_;
	osl_scop_p scop_ = nullptr;

	isl_space *param_space_ = nullptr;
	isl_set *context_ = nullptr;
	isl_union_set *domain_ = nullptr;
	isl_union_map *schedule_ = nullptr;
	isl_union_map *reads_ = nullptr;
	isl_union_map *writes_ = nullptr;
	isl_union_map *may_writes_ = nullptr;

	__isl_give isl_space *isl_domain_space_from_statement(osl_statement_p stmt);
	__isl_give isl_set *isl_set_from_statement(osl_statement_p stmt);
	__isl_give isl_map *isl_schedule_from_statement(osl_statement_p stmt);
};

} // namespace pesto::ir
