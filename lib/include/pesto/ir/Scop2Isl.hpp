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

namespace pesto {

namespace ir {

class Scop2Isl {

  public:
	Scop2Isl(isl_ctx *ctx);
	virtual ~Scop2Isl();

	/**
	 * Convert osl_scop_p to isl_union_set
	 * @param scop
	 */
	void convert(osl_scop_p scop);

	__isl_give isl_space *get_param_space() const;
	__isl_give isl_set *get_context() const;
	__isl_give isl_union_set *get_domains() const;
	__isl_give isl_union_map *get_schedules() const;
	__isl_give isl_union_map *get_reads() const;
	__isl_give isl_union_map *get_writes() const;
	__isl_give isl_union_map *get_may_writes() const;

  private:
	isl_ctx *ctx_;
	osl_scop_p scop_;

	isl_space *param_space_;
	isl_set *context_;
	isl_union_set *domain_;
	isl_union_map *schedule_;
	isl_union_map *reads_;
	isl_union_map *writes_;
	isl_union_map *may_writes_;

	__isl_give isl_space *isl_domain_space_from_statement(osl_statement_p stmt);
	__isl_give isl_set *isl_set_from_statement(osl_statement_p stmt);
	__isl_give isl_map *isl_schedule_from_statement(osl_statement_p stmt);
};

} // namespace ir

} // namespace pesto
