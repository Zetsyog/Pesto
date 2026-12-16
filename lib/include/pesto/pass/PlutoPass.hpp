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
	/**
	 * pesto's own options of the pass. Pluto's options (the "options" object of the JSON configuration,
	 * named as in Pluto) are set on pluto().
	 */
	struct Options {
		/** "check_legality": check that Pluto's schedule respects the dependences of the original one. */
		bool should_check_legality = true;
	};

	PlutoPass();
	explicit PlutoPass(Options options);
	~PlutoPass() override;

	const Options &options() const {
		return options_;
	}

	/** Pluto and its options (PlutoOptions, pluto/pluto.h). */
	PlutoWrapper &pluto() {
		return pluto_;
	}
	const PlutoWrapper &pluto() const {
		return pluto_;
	}

	Bundle apply(Bundle &&bundle) override;
	std::set<std::string> input_ir() const override;
	std::string output_ir() const override;

  private:
	Options options_;
	PlutoWrapper pluto_;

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
