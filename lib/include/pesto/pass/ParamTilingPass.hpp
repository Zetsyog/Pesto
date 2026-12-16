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

enum class ParamTilingType { RECTANGULAR, ALGEBRAIC, SCHEDULED, LAST_DIM_RECT };

/** What param-tiling does when Pluto skewed the tile loops. */
enum class SkewedTilesPolicy {
	ERROR,	   /**< reject the scop (default) */
	SCHEDULED, /**< experimental run-time scheduled tiling of the two outermost tiled levels */
};

enum class VolumeCheckTrigger {
	NEVER,
	ALWAYS,
	FIRST_OUTER_ITERATOR_DEPENDENCY,
};

enum class BoundComputeMethod {
	FILL_LAST,
	FILL_FIRST,
};

enum class BoundCorrectionStrategy {
	NO_CORRECTION,
	SHOUT_AND_DIE,
	SHOUT_AND_CONTINUE,
	CORRECT,
};

enum class VolumeCheckStrategy {
	NO_CHECK,
	CHECK_AND_WARN,
	CHECK_AND_DIE,
	NO_TILE_UNTIL_THRESHOLD,
	DYNAMIC_TILE_UNTIL_THRESHOLD,
};

/**
 * A pass that performs a parametric tiling over the Clast of each OslScop
 */
class ParamTilingPass : public IPass {
  public:
	bool gen_trahrhe;
	bool trahrhe_use_dichotomy;

	ParamTilingPass();
	virtual ~ParamTilingPass();

	virtual Bundle apply(Bundle &&bundle) override;

	virtual std::set<std::string> inputIR() const override;
	virtual std::string outputIR() const override;

	/**
	 * @brief given a depth, return the tiling type
	 * @param depth the depth of the loop to tile
	 * @return the tiling type
	 */
	pesto::pass::ParamTilingType getTilingType(size_t depth);

	/**
	 * @brief push a tiling type to the list of tiling types
	 * @param type the tiling type to push
	 */
	void pushTilingType(pesto::pass::ParamTilingType type);

	void setGenClastPass(std::unique_ptr<GenClastPass> pass);
	/** Clast generation used before tiling (preset with optFirstLevel=-1, optLastLevel=1). */
	GenClastPass &getGenClastPass() {
		return *this->gen_clast_pass;
	}

	/**
	 * @brief clear the list of tiling types
	 */
	void clearTilingTypes();

	void setBoundComputeMethod(pesto::pass::BoundComputeMethod method);
	void setBoundCorrectionStrategy(pesto::pass::BoundCorrectionStrategy strategy);
	void setVolumeCheckStrategy(pesto::pass::VolumeCheckStrategy strategy);
	void setVolumeCheckTrigger(pesto::pass::VolumeCheckTrigger trigger);
	void setVolumeCheckThreshold(std::string threshold);
	void setSkewedTilesPolicy(pesto::pass::SkewedTilesPolicy policy);

  private:
	/* polyhedral stuff */
	isl_ctx *ctx;		  /* isl context */
	isl_printer *printer; /* isl printer, used to print isl objects to string */

	std::vector<ParamTilingType> tilingTypes;

	/* stmt utilities */
	int insertedStmts;

	/* str utilities */
	std::vector<std::shared_ptr<std::string>> names; /* those string should survive till the end of pesto */

	std::vector<std::pair<int, std::string>> trahrheDomainList_; /* trahrhe domains */

	/**
	 * Tiling dimensions already claimed, keyed by their tile loop.
	 * Non-owning: the ptile::TilingData lives in the owning group's vector.
	 * Several groups can share one tile loop (Pluto emits a single t4 loop
	 * enclosing both the init loop and the compute nest); they must share
	 * ONE partition, otherwise the OpenMP loop bound and the tile bounds
	 * come from different Ehrhart polynomials.
	 */
	std::map<struct clast_for *, ptile::TilingData *> sharedTilingData_;

	/* code gen */
	int id;
	std::vector<std::pair<int, std::string>> statements; /* list of statements id and their content */
	std::vector<std::string> varList;
	/* Runtime schedule header (scheduled tiling): the init functions of every group, written once next to
	 * the output file. */
	std::string scheduleHeader;

	pesto::pass::BoundComputeMethod boundComputeMethod;
	pesto::pass::BoundCorrectionStrategy boundCorrectionStrategy;
	pesto::pass::VolumeCheckStrategy volumeCheckStrategy;
	VolumeCheckTrigger volumeCheckTrigger;
	std::optional<std::string> volumeCheckThreshold;
	SkewedTilesPolicy skewedTilesPolicy;

	std::unique_ptr<GenClastPass> gen_clast_pass;

	bool areTileSkewed(osl_scop_p &scop);
	std::optional<std::pair<int, int>> getSkewedTilingDimensions(osl_statement_p stmt);

	void undoTileSkewing(osl_scop_p &scop);

	/* param tiling methods */
	std::vector<std::unique_ptr<ptile::StmtGroup>> computeStmtGroups(CloogProgram *cloogProgram,
																	 struct clast_root *root);

	void tileGroup(CloogProgram *cloogProgram, CloogOptions *cloogOptions, struct clast_root *root,
				   ptile::StmtGroup &group);

	void associateTilingFor(struct clast_root *root, ptile::StmtGroup &group);

	int islFirstTilingDimIdx(ptile::StmtGroup &group);

	void insertStatements(CloogOptions *cloogOptions, struct clast_root *root, ptile::TilingData &data);

	void replaceInnerForBounds(CloogProgram *cloogProgram, ptile::StmtGroup &group, ptile::TilingData &data);

	void replaceOuterForBounds(ptile::StmtGroup &group, ptile::TilingData &data);

	void generateStatements(ptile::StmtGroup &group);

	__isl_give isl_set *dropTilingConstraints(__isl_take isl_set *set, ptile::StmtGroup &group);

	__isl_give isl_set *moveNonTiledDimensionsToParameters(__isl_take isl_set *set, ptile::StmtGroup &group);

	void declareVariable(std::string varName);

	void declareGroupVariables(ptile::StmtGroup &group);

	void computeTrahrheDomain(ptile::StmtGroup &group);

	void updateOmpPragma(ptile::StmtGroup &group);

	__isl_give isl_set *removeTilingDimensions(ptile::StmtGroup &group, __isl_take isl_set *domain);

	pesto::ptile::ParamTilingCodegen getCodegen(ptile::StmtGroup &group, ptile::TilingData &data);

	void computeTilingDataBoundExpr(CloogProgram *cloogProgram, ptile::StmtGroup &group, ptile::TilingData &data);

	int computeDataTilingDepth(struct clast_root *root, ptile::StmtGroup &group, ptile::TilingData &data);

	void computeUntiledDomain(CloogProgram *cloogProgram, ptile::StmtGroup &group);

	/**
	 * Throws when the tile bounds of `group` would not cover every statement of
	 * the group. The tile volumes and bounds are computed on the domain of the
	 * innermost loop around the group's deepest statement: a statement of the
	 * group with a larger domain on the tiled dimensions would lose its first
	 * iterations.
	 */
	void checkGroupCoverage(struct clast_root *root, ptile::StmtGroup &group);

	/**
	 * Throws when an expression the pass does not rewrite (a guard, the bounds of
	 * an untiled loop, an assignment) still uses the iterator of a
	 * tile loop that the pass replaces: the iterator then counts parametric
	 * tiles, and the expression no longer means what CLooG generated it for.
	 */
	void checkStaleTileReferences(struct clast_root *root);
};

} // namespace pass

} // namespace pesto
