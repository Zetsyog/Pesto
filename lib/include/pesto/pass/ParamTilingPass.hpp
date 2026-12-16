/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <vector>

#include <memory>
#include <set>
#include <string>
#include <utility>

#include <cloog/cloog.h>
#include <isl/ctx.h>
#include <isl/printer.h>

#include <pesto/pass/GenClastPass.hpp>
#include <pesto/pass/Pass.hpp>
#include <pesto/pass/PlutoPass.hpp>

#include <isl/set.h>

namespace pesto::ptile {
struct StmtGroup;
struct TilingData;
class ParamTilingCodegen;
} // namespace pesto::ptile

namespace pesto {

namespace pass {

/**
 * Parametric tiling of the clast (`param-tiling`): tile sizes are the DIV0, DIV1, ... macros of the
 * generated code. See doc/passes/ParamTilingPass.md.
 */
class ParamTilingPass : public IPass {
  public:
	/** How a tiled level is tiled ("types"). */
	enum class TilingType { kRectangular, kAlgebraic, kScheduled, kLastDimRect };

	/** What the pass does when Pluto skewed the tile loops ("skewed-tiles"). */
	enum class SkewedTilesPolicy {
		kError,		/**< reject the scop (default) */
		kScheduled, /**< experimental run-time scheduled tiling of the two outermost tiled levels */
	};

	/** "volumeCheck.trigger". */
	enum class VolumeCheckTrigger {
		kNever,
		kAlways,
		kFirstOuterIteratorDependency,
	};

	/** "bound-compute-method". */
	enum class BoundComputeMethod {
		kFillLast,
		kFillFirst,
	};

	/** "boundCorrectionStrategy". */
	enum class BoundCorrectionStrategy {
		kNoCorrection,
		kShoutAndDie,
		kShoutAndContinue,
		kCorrect,
	};

	/** "volumeCheck.strategy". */
	enum class VolumeCheckStrategy {
		kNoCheck,
		kCheckAndWarn,
		kCheckAndDie,
		kNoTileUntilThreshold,
		kDynamicTileUntilThreshold,
	};

	/** One field per JSON key of doc/passes/ParamTilingPass.md. */
	struct Options {
		/** "gen-trahrhe": write the trahrhe headers of the algebraic tiles. */
		bool should_gen_trahrhe = false;
		/** "trahrhe-use-dichotomy". */
		bool should_use_trahrhe_dichotomy = true;
		/** "bound-compute-method". */
		BoundComputeMethod bound_compute_method = BoundComputeMethod::kFillLast;
		/** "types": one per tiled level, the last one for the deeper levels. Empty: algebraic. */
		std::vector<TilingType> tiling_types;
		/** "boundCorrectionStrategy". */
		BoundCorrectionStrategy bound_correction_strategy = BoundCorrectionStrategy::kNoCorrection;
		/** "volumeCheck.strategy". */
		VolumeCheckStrategy volume_check_strategy = VolumeCheckStrategy::kDynamicTileUntilThreshold;
		/** "volumeCheck.trigger". */
		VolumeCheckTrigger volume_check_trigger = VolumeCheckTrigger::kFirstOuterIteratorDependency;
		/** "volumeCheck.threshold". */
		std::optional<std::string> volume_check_threshold;
		/** "skewed-tiles". */
		SkewedTilesPolicy skewed_tiles_policy = SkewedTilesPolicy::kError;
		/** "clast": clast generation before tiling. */
		GenClastPass::Options gen_clast = GenClastPass::Options::for_tiling();
	};

	ParamTilingPass();
	explicit ParamTilingPass(Options options);
	~ParamTilingPass() override;

	const Options &options() const {
		return options_;
	}

	Bundle apply(Bundle &&bundle) override;
	std::set<std::string> input_ir() const override;
	std::string output_ir() const override;

  private:
	Options options_;

	/* polyhedral stuff */
	isl_ctx *ctx_;		   /* isl context */
	isl_printer *printer_; /* isl printer, used to print isl objects to string */

	/* the tiling types of the current run: the options', or the scheduled fallback */
	std::vector<TilingType> tiling_types_;
	TilingType get_tiling_type(std::size_t depth);
	void push_tiling_type(TilingType type);
	void clear_tiling_types();

	/* stmt utilities */
	int inserted_stmts_;

	/* str utilities */
	std::vector<std::shared_ptr<std::string>> names_; /* those string should survive till the end of pesto */

	std::vector<std::pair<int, std::string>> trahrhe_domain_list_; /* trahrhe domains */

	/**
	 * Tiling dimensions already claimed, keyed by their tile loop.
	 * Non-owning: the ptile::TilingData lives in the owning group's vector.
	 * Several groups can share one tile loop (Pluto emits a single t4 loop
	 * enclosing both the init loop and the compute nest); they must share
	 * ONE partition, otherwise the OpenMP loop bound and the tile bounds
	 * come from different Ehrhart polynomials.
	 */
	std::map<struct clast_for *, ptile::TilingData *> shared_tiling_data_;

	/* code gen */
	int id_;
	std::vector<std::pair<int, std::string>> statements_; /* list of statements id and their content */
	std::vector<std::string> var_list_;
	/* Runtime schedule header (scheduled tiling): the init functions of every group, written once next to
	 * the output file. */
	std::string schedule_header_;

	bool are_tile_skewed(osl_scop_p &scop);
	std::optional<std::pair<int, int>> get_skewed_tiling_dimensions(osl_statement_p stmt);

	void undo_tile_skewing(osl_scop_p &scop);

	/* param tiling methods */
	std::vector<std::unique_ptr<ptile::StmtGroup>> compute_stmt_groups(CloogProgram *cloog_program,
																	   struct clast_root *root);

	void tile_group(CloogProgram *cloog_program, CloogOptions *cloog_options, struct clast_root *root,
					ptile::StmtGroup &group);

	void associate_tiling_for(struct clast_root *root, ptile::StmtGroup &group);

	int isl_first_tiling_dim_idx(ptile::StmtGroup &group);

	void insert_statements(CloogOptions *cloog_options, struct clast_root *root, ptile::TilingData &data);

	void replace_inner_for_bounds(CloogProgram *cloog_program, ptile::StmtGroup &group, ptile::TilingData &data);

	void replace_outer_for_bounds(ptile::StmtGroup &group, ptile::TilingData &data);

	void generate_statements(ptile::StmtGroup &group);

	__isl_give isl_set *drop_tiling_constraints(__isl_take isl_set *set, ptile::StmtGroup &group);

	__isl_give isl_set *move_non_tiled_dimensions_to_parameters(__isl_take isl_set *set, ptile::StmtGroup &group);

	void declare_variable(std::string var_name);

	void declare_group_variables(ptile::StmtGroup &group);

	void compute_trahrhe_domain(ptile::StmtGroup &group);

	void update_omp_pragma(ptile::StmtGroup &group);

	__isl_give isl_set *remove_tiling_dimensions(ptile::StmtGroup &group, __isl_take isl_set *domain);

	pesto::ptile::ParamTilingCodegen get_codegen(ptile::StmtGroup &group, ptile::TilingData &data);

	void compute_tiling_data_bound_expr(CloogProgram *cloog_program, ptile::StmtGroup &group, ptile::TilingData &data);

	int compute_data_tiling_depth(struct clast_root *root, ptile::StmtGroup &group, ptile::TilingData &data);

	void compute_untiled_domain(CloogProgram *cloog_program, ptile::StmtGroup &group);

	/**
	 * Throws when the tile bounds of `group` would not cover every statement of
	 * the group. The tile volumes and bounds are computed on the domain of the
	 * innermost loop around the group's deepest statement: a statement of the
	 * group with a larger domain on the tiled dimensions would lose its first
	 * iterations.
	 */
	void check_group_coverage(struct clast_root *root, ptile::StmtGroup &group);

	/**
	 * Throws when an expression the pass does not rewrite (a guard, the bounds of
	 * an untiled loop, an assignment) still uses the iterator of a
	 * tile loop that the pass replaces: the iterator then counts parametric
	 * tiles, and the expression no longer means what CLooG generated it for.
	 */
	void check_stale_tile_references(struct clast_root *root);
};

} // namespace pass

} // namespace pesto
