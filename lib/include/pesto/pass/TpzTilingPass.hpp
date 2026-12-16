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
	/**
	 * How the inner domain bounds the reduction dimension.
	 * kTight: intersect with the deepest statements' domain (best balance, but
	 *         drops outer points where the reduction is empty: wrong on cholesky).
	 * kAuto:  tight when the reduction covers the outer domain, wide otherwise.
	 * kWide:  always 0 <= t_red <= t_outer.
	 */
	enum class ReductionExtent { kTight, kAuto, kWide };

	/**
	 * Where max_cut_volume() comes from.
	 * kScript:  the generated code includes "maxcut.h", to build with
	 *           utilities/gen_maxcut.py for each DIV0 (command in a comment).
	 * kTrahrhe: the pass writes <output>.maxcut.h with Trahrhe, exact and valid
	 *           for every DIV0 and every parameter value.
	 */
	enum class MaxcutSource { kScript, kTrahrhe };

	/** One field per JSON key of doc/passes/TpzTilingPass.md. */
	struct Options {
		/** "useMinVolume". */
		bool should_use_min_volume = false;
		/** "reductionTileAboveGap": where the reduction tile loop goes. Unset: chosen by the pass. */
		std::optional<bool> should_tile_reduction_above_gap;
		/** "tileReduction": tile the reduction dimension. */
		bool should_tile_reduction = true;
		/** "reductionExtent". */
		ReductionExtent reduction_extent = ReductionExtent::kAuto;
		/** "maxcut". */
		MaxcutSource maxcut_source = MaxcutSource::kScript;
		/** "clast": clast generation before tiling. */
		GenClastPass::Options gen_clast = GenClastPass::Options::for_tiling();
	};

	TpzTilingPass();
	explicit TpzTilingPass(Options options);
	~TpzTilingPass() override;

	const Options &options() const {
		return options_;
	}

	Bundle apply(Bundle &&bundle) override;

	std::set<std::string> input_ir() const override {
		return {pesto::ir::OpenScopIR::get_id()};
	}
	std::string output_ir() const override {
		return pesto::ir::ClastIR::get_id();
	}

  private:
	Options options_;

	isl_ctx *ctx_;
	isl_printer *printer_;

	std::vector<std::unique_ptr<std::string>> string_keep_alive_;
	int inserted_stmts_;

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

	bool is_canonical_layout(__isl_keep isl_union_set *deltas, __isl_keep isl_union_map *schedules);

	struct clast_stmt *diag_tail_ = nullptr;

	bool has_scalar_in_reduction_ = false;

	std::vector<std::string> scalar_writes_;
};

} // namespace pesto::pass
