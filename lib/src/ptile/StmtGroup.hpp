/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <cloog/cloog.h>
#include <isl/set.h>

#include "ptile/ParamTilingCodegen.hpp"

namespace pesto::ptile {

/**
 * Holds information needed to generate trahrhe code
 * Associate outer tiling for to its corresponding inner tiling for
 * Also holds the tiling depth and the codegen data
 */
struct TilingData {
	int id;
	struct clast_for *outer_for;
	struct clast_for *inner_for; /* representative: inner_fors.front() */
	/**
	 * All point loops on this tiled dimension.
	 * Pluto's intra-tile optimisation can fission the tile body, leaving several
	 * sibling clast_for on the same scattering dimension. All of them must get
	 * the same rewritten bounds.
	 */
	std::vector<struct clast_for *> inner_fors;
	int tiling_depth;
	unsigned int head_stmt_id;
	unsigned int body_stmt_id;
	std::string inner_for_lb_expr;
	std::string inner_for_ub_expr;

	// codegen helper
	std::unique_ptr<ptile::NameHelper> name_helper;
	std::unique_ptr<ptile::NameHelper> trahrhe_name_helper;
};

struct StmtGroup {
  public:
	int id;
	std::vector<struct clast_user_stmt *> stmts;
	/**
	 * The parent for of the statements in the group
	 */
	struct clast_for *stmt_parent_for;

	/**
	 * The first inner for of the group
	 */
	struct clast_for *first_inner_for;
	/**
	 * The outermost for of the group
	 * It is the loop iterating over tiles common to all statements in the group
	 */
	struct clast_for *outermost_for;

	/**
	 * The number of dimensions that have been moved to the tiling space
	 */
	size_t moved_dimensions_count = 0;
	/**
	 * The domain representing the inner loop nest, without the tiling dimensions
	 * This will be used to generate trahrhe expressions, and compute back original loop bounds
	 */
	isl_set *untiled_domain;

	/**
	 * A vector of TilingData
	 */
	std::vector<std::unique_ptr<TilingData>> tiling_data;

	/** TilingData owned by another group but enclosing this group's statements.
	 *  Their constraints must be dropped and their lb/ub added as parameters,
	 *  exactly like our own — otherwise Trahrhe emits Pluto's raw tile index. */
	std::vector<TilingData *> borrowed_tiling_data;

	/** This group's own point loop for each tiling dimension (owned or borrowed).
	 *  A shared TilingData's inner_for is the OWNER's point loop; in a borrowing
	 *  group the point loop of the same tile loop may sit on another scattering
	 *  dimension (2mm: t7 in the owner, t9 in the borrower). */
	std::map<const TilingData *, struct clast_for *> inner_for_of;

	/** The point loop of `d` as seen from this group's statements. */
	struct clast_for *inner_for(const TilingData *d) const {
		auto it = inner_for_of.find(d);
		return it != inner_for_of.end() ? it->second : d->inner_for;
	}

	/** Owned + borrowed. Every tiling dimension that ENCLOSES this group's
	 *  statements, regardless of which group owns its partition.
	 *  Use this everywhere the tiling STRUCTURE is inspected. Use tilingData
	 *  alone only where code is GENERATED (a group emits only its own). */
	std::vector<TilingData *> all_tiling_data() const {
		std::vector<TilingData *> all;
		all.reserve(tiling_data.size() + borrowed_tiling_data.size());
		for (auto &d : tiling_data) {
			all.push_back(d.get());
		}
		for (auto *d : borrowed_tiling_data) {
			all.push_back(d);
		}
		return all;
	}

	/**
	 * Holds domain information to pass to trahrhe software
	 * First element is the number of algebraically tiled dimensions
	 * Second element is the domain in isl string format
	 */
	std::vector<std::pair<int, std::string>> trahrhe_domains;

	~StmtGroup();
};

} // namespace pesto::ptile
