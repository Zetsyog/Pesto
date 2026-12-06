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
#include <pesto/maths/Maths.hpp>
#include <pesto/metadata/Macro.hpp>
#include <pesto/metadata/VarDecl.hpp>
#include <pesto/pass/Pass.hpp>
#include <pesto/pass/clast/GenClast.hpp>

namespace pesto::pass {

namespace ptile {
class ClastTilingPair {
  public:
	unsigned int depth; // tiling depth

	bool underGap = false; // tile loop placed inside t2 instead of at the top

	struct clast_for *innerFor;
	struct clast_for *outerFor;

	std::vector<struct clast_for *> outerFors;		 // une enveloppe par nid
	std::vector<clast_user_stmt *> outerHeaderStmts; // lbzt3/ubzt3, avant chaque enveloppe
	std::vector<clast_user_stmt *> outerBodyStmts;	 // lbt3/ubt3, dans chaque enveloppe

	struct clast_user_stmt *outerHeaderStmt = nullptr;
	struct clast_user_stmt *outerBodyStmt = nullptr;
	std::vector<struct clast_user_stmt *> innerBodyStmts0;
	std::vector<struct clast_user_stmt *> innerBodyStmts1;
	struct clast_user_stmt *innerBodyStmt0 = nullptr; // == innerBodyStmts0[0], kept for the null checks
	struct clast_user_stmt *innerBodyStmt1 = nullptr;
	// Bornes de la boucle de reduction, une paire (LB, UB) par nid, capturees
	// en texte avant toute reecriture des bornes par insertInnerLoopBounds.
	std::vector<std::pair<std::string, std::string>> redBounds;
};
} // namespace ptile

class TpzTilingPass : public IPass {
  public:
	TpzTilingPass();
	virtual ~TpzTilingPass();

	virtual Bundle apply(Bundle &&bundle) override;

	virtual std::set<std::string> inputIR() const override {
		return {pesto::ir::OpenScopIR::getID()};
	}
	virtual std::string outputIR() const override {
		return pesto::ir::ClastIR::getID();
	};

	void setUseMinVolume(bool use) {
		this->useMinVolume = use;
	}

	void setReductionAboveGap(bool v) {
		reductionAboveGap_ = v;
	}
	void setTileReduction(bool v) {
		this->tileReduction_ = v;
	}

	/**
	 * How the inner domain bounds the reduction dimension.
	 * Tight: intersect with the deepest statements' domain (best balance, but
	 *        drops outer points where the reduction is empty: wrong on cholesky).
	 * Auto:  tight when the reduction covers the outer domain, wide otherwise.
	 * Wide:  always 0 <= t_red <= t_outer.
	 */
	enum class ReductionExtent { Tight, Auto, Wide };
	void setReductionExtent(ReductionExtent v) {
		this->reductionExtent_ = v;
	}

	/**
	 * Where max_cut_volume() comes from.
	 * Script:  the generated code includes "maxcut.h", to build with
	 *          utilities/gen_maxcut.py for each DIV0 (command in a comment).
	 * Trahrhe: the pass writes <output>.maxcut.h with Trahrhe, exact and valid
	 *          for every DIV0 and every parameter value.
	 */
	enum class MaxcutSource { Script, Trahrhe };
	void setMaxcutSource(MaxcutSource v) {
		this->maxcutSource_ = v;
	}

	/** Clast generation used before tiling (preset with optFirstLevel=-1, optLastLevel=1). */
	GenClastPass &getGenClastPass() {
		return *this->genClastPass;
	}
	void setGenClastPass(std::unique_ptr<GenClastPass> pass);

  private:
	isl_ctx *ctx;
	isl_printer *printer;

	std::vector<std::unique_ptr<std::string>> stringKeepAlive;
	int insertedStmts;

	/* options */
	bool useMinVolume = false;
	std::unique_ptr<GenClastPass> genClastPass;
	/* end options*/

	void tileClastFor(Bundle &bundle, struct clast_for *clastFor, pesto::maths::Vec2i slope);

	std::vector<ptile::ClastTilingPair> computeTilingPairs(pesto::ir::ClastIR &clastIR, struct clast_for *clastFor);

	void insertOuterForLoop(pesto::Bundle &bundle, std::vector<ptile::ClastTilingPair> &clastTilingPairs);

	__isl_give isl_set *computeInnerDomain(pesto::ir::ClastIR &clastIR,
										   std::vector<ptile::ClastTilingPair> &clastTilingPairs);

	void generateTrahrheHeaders(pesto::Bundle &bundle, isl_set *innerDomain);

	/** Writes <output>.maxcut.h (max_cut_volume) with Trahrhe and returns its file name. Throws on failure. */
	std::string generateMaxcutHeader(pesto::Bundle &bundle, isl_set *innerDomain);

	void codegen(Bundle &bundle, std::vector<ptile::ClastTilingPair> &clastTilingPairs, isl_set *innerDomain,
				 pesto::maths::Vec2i slope);

	void insertInnerLoopBounds(std::vector<ptile::ClastTilingPair> &clastTilingPairs);

	std::pair<std::string, std::string> computeInnerMinMaxStr(isl_set *innerDomain, unsigned dimIdx);

	// The point coordinate (second scattering dimension) of the statements in
	// a gap-body tail, as a C expression of the gap iterator. Empty when the
	// statements do not all sit at one affine, single-valued coordinate.
	std::string tailPointExpr(pesto::ir::ClastIR &clastIR, struct clast_stmt *tail, const char *gapIt);

	void insertOmpPragmas(pesto::ir::ClastIR &clastIR, std::vector<ptile::ClastTilingPair> &clastTilingPairs);

	std::optional<pesto::maths::Vec2i> computeDepDistanceVector(osl_scop_p scop);

	bool zTileable_ = true;
	bool isReductionTileable(osl_scop_p scop);
	bool hoistingLegal_ = true;
	bool isHoistingLegal(osl_scop_p scop);
	bool underGapLegal_ = true;
	bool hasReduction_ = false;

	std::optional<bool> reductionAboveGap_; // non renseigné = automatique

	bool tileReduction_ = true;

	ReductionExtent reductionExtent_ = ReductionExtent::Auto;

	MaxcutSource maxcutSource_ = MaxcutSource::Script;

	bool isCanonicalLayout(__isl_keep isl_union_set *deltas, __isl_keep isl_union_map *schedules);

	struct clast_stmt *diagTail_ = nullptr;

	bool scalarInReduction_ = false;

	std::vector<std::string> scalarWrites_;
};

} // namespace pesto::pass
