/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <pesto/PlutoWrapper.hpp>
#include <pesto/pass/Pass.hpp>

#include <isl/ctx.h>
#include <isl/union_map.h>
#include <isl/union_set.h>

#include <pluto/pluto.h>

namespace pesto {

namespace pass {

/**
 * A generic pass that runs Pluto on each OslScop of the program
 */
class PlutoPass : public IPass {
  public:
	PlutoPass();
	virtual ~PlutoPass();

	virtual Bundle apply(Bundle &&bundle) override;
	virtual std::set<std::string> input_ir() const override;
	virtual std::string output_ir() const override;

	PlutoWrapper &get_pluto();

	void set_check_legality(bool should_check) {
		this->should_check_legality_ = should_check;
	}

  private:
	PlutoWrapper pluto_;
	bool should_check_legality_ = true;

	__isl_give isl_union_map *compute_deps(isl_ctx *ctx, osl_scop_p scop);
	__isl_give isl_union_map *violated_deps(isl_ctx *ctx, osl_scop_p scop, __isl_keep isl_union_map *deps,
											__isl_keep isl_union_set *orig_domains, bool *reliable);
	/** Post-pluto schedule, re-expressed on the ORIGINAL (pre-pluto) statement
	 *  domains: { D_orig -> Scat }. Returns nullptr if the projection fails. */
	__isl_give isl_union_map *projected_schedule(isl_ctx *ctx, osl_scop_p scop, __isl_keep isl_union_set *orig_domains,
												 bool *reliable);
	/** Outermost scattering dimension that is a real loop AND carries no dependence.
	 *  Returns -1 if there is none. Scattering dims are 0-based; the CLooG iterator
	 *  for dim d is "t<d+1>". */
	int find_parallel_dim(isl_ctx *ctx, osl_scop_p scop, __isl_keep isl_union_map *deps,
						  __isl_keep isl_union_set *orig_domains);
};

} // namespace pass

} // namespace pesto
