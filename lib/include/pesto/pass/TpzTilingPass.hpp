/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include <isl/ctx.h>
#include <isl/printer.h>
#include <isl/set.h>

#include <pesto/ir/ClastIR.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/metadata/Macro.hpp>
#include <pesto/metadata/VarDecl.hpp>
#include <pesto/pass/GenClastPass.hpp>
#include <pesto/pass/Pass.hpp>

namespace pesto::maths {
class Vec2i;
} // namespace pesto::maths

namespace pesto::ptile {
class ClastTilingPair;
} // namespace pesto::ptile

namespace pesto::pass {

class TpzTilingPass : public IPass {
  public:
	TpzTilingPass();
	virtual ~TpzTilingPass();

	virtual Bundle apply(Bundle &&bundle) override;

	virtual std::set<std::string> input_ir() const override {
		return {pesto::ir::OpenScopIR::get_id()};
	}
	virtual std::string output_ir() const override {
		return pesto::ir::ClastIR::get_id();
	};

	void set_use_min_volume(bool should_use) {
		this->should_use_min_volume_ = should_use;
	}

	void set_reduction_above_gap(bool is_enabled) {
		reduction_above_gap_ = is_enabled;
	}
	void set_tile_reduction(bool is_enabled) {
		this->should_tile_reduction_ = is_enabled;
	}

	/**
	 * How the inner domain bounds the reduction dimension.
	 * Tight: intersect with the deepest statements' domain (best balance, but
	 *        drops outer points where the reduction is empty: wrong on cholesky).
	 * Auto:  tight when the reduction covers the outer domain, wide otherwise.
	 * Wide:  always 0 <= t_red <= t_outer.
	 */
	enum class ReductionExtent { kTight, kAuto, kWide };
	void set_reduction_extent(ReductionExtent v) {
		this->reduction_extent_ = v;
	}

	/**
	 * Where max_cut_volume() comes from.
	 * Script:  the generated code includes "maxcut.h", to build with
	 *          utilities/gen_maxcut.py for each DIV0 (command in a comment).
	 * Trahrhe: the pass writes <output>.maxcut.h with Trahrhe, exact and valid
	 *          for every DIV0 and every parameter value.
	 */
	enum class MaxcutSource { kScript, kTrahrhe };
	void set_maxcut_source(MaxcutSource v) {
		this->maxcut_source_ = v;
	}

	/** Clast generation used before tiling (preset with optFirstLevel=-1, optLastLevel=1). */
	GenClastPass &get_gen_clast_pass() {
		return *this->gen_clast_pass_;
	}
	void set_gen_clast_pass(std::unique_ptr<GenClastPass> pass);

  private:
	isl_ctx *ctx_;
	isl_printer *printer_;

	std::vector<std::unique_ptr<std::string>> string_keep_alive_;
	int inserted_stmts_;

	/* options */
	bool should_use_min_volume_ = false;
	std::unique_ptr<GenClastPass> gen_clast_pass_;
	/* end options*/

	void tile_clast_for(Bundle &bundle, struct clast_for *loop, pesto::maths::Vec2i slope);

	std::vector<ptile::ClastTilingPair> compute_tiling_pairs(pesto::ir::ClastIR &clast_ir, struct clast_for *loop);

	void insert_outer_for_loop(pesto::Bundle &bundle, std::vector<ptile::ClastTilingPair> &clast_tiling_pairs);

	__isl_give isl_set *compute_inner_domain(pesto::ir::ClastIR &clast_ir,
											 std::vector<ptile::ClastTilingPair> &clast_tiling_pairs);

	void generate_trahrhe_headers(pesto::Bundle &bundle, isl_set *inner_domain);

	/** Writes <output>.maxcut.h (max_cut_volume) with Trahrhe and returns its file name. Throws on failure. */
	std::string generate_maxcut_header(pesto::Bundle &bundle, isl_set *inner_domain);

	void codegen(Bundle &bundle, std::vector<ptile::ClastTilingPair> &clast_tiling_pairs, isl_set *inner_domain,
				 pesto::maths::Vec2i slope);

	void insert_inner_loop_bounds(std::vector<ptile::ClastTilingPair> &clast_tiling_pairs);

	std::pair<std::string, std::string> compute_inner_min_max_str(isl_set *inner_domain, unsigned dim_idx);

	// The point coordinate (second scattering dimension) of the statements in
	// a gap-body tail, as a C expression of the gap iterator. Empty when the
	// statements do not all sit at one affine, single-valued coordinate.
	std::string tail_point_expr(pesto::ir::ClastIR &clast_ir, struct clast_stmt *tail, const char *gap_it);

	void insert_omp_pragmas(pesto::ir::ClastIR &clast_ir, std::vector<ptile::ClastTilingPair> &clast_tiling_pairs);

	std::optional<pesto::maths::Vec2i> compute_dep_distance_vector(osl_scop_p scop);

	bool is_z_tileable_ = true;
	bool is_reduction_tileable(osl_scop_p scop);
	bool is_hoisting_legal_ = true;
	bool is_hoisting_legal(osl_scop_p scop);
	bool is_under_gap_legal_ = true;
	bool has_reduction_ = false;

	std::optional<bool> reduction_above_gap_; // non renseigné = automatique

	bool should_tile_reduction_ = true;

	ReductionExtent reduction_extent_ = ReductionExtent::kAuto;

	MaxcutSource maxcut_source_ = MaxcutSource::kScript;

	bool is_canonical_layout(__isl_keep isl_union_set *deltas, __isl_keep isl_union_map *schedules);

	struct clast_stmt *diag_tail_ = nullptr;

	bool has_scalar_in_reduction_ = false;

	std::vector<std::string> scalar_writes_;
};

} // namespace pesto::pass
