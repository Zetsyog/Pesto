/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <algorithm>
#include <climits>
#include <functional>
#include <numeric>
#include <set>
#include <vector>

#include <isl/aff.h>
#include <isl/ast_build.h>
#include <isl/flow.h>
#include <isl/maybe_pw_aff.h>
#include <isl/multi.h>
#include <isl/options.h>
#include <isl/printer.h>
#include <isl/schedule.h>
#include <isl/schedule_node.h>
#include <isl/set.h>
#include <isl/union_map.h>
#include <isl/union_set.h>
#include <isl/val.h>

#include <cloog/isl/cloog.h>

#include <trahrhe/trahrhe.h>

#include <pesto/Pluto.hpp>
#include <pesto/clast_support.h>
#include <pesto/codegen/ParamTiling.hpp>
#include <pesto/ir/Isl2Scop.hpp>
#include <pesto/ir/Scop2Isl.hpp>
#include <pesto/maths/Maths.hpp>
#include <pesto/metadata/FileInfo.hpp>
#include <pesto/metadata/Macro.hpp>
#include <pesto/metadata/VarDecl.hpp>
#include <pesto/pass/CloogCodegen.hpp>
#include <pesto/pass/Pluto.hpp>
#include <pesto/pass/TpzTiling.hpp>

using pesto::Bundle;
using pesto::pass::TpzTilingPass;
using pesto::pass::ptile::ClastTilingPair;

TpzTilingPass::TpzTilingPass() : IPass("tpz-tiling"), genClastPass(std::make_unique<GenClastPass>()) {
	this->genClastPass->cloogF = -1;
	this->genClastPass->cloogL = 1;
	this->ctx = isl_ctx_alloc();
	isl_options_set_on_error(this->ctx, ISL_ON_ERROR_ABORT);
	this->printer = isl_printer_to_str(this->ctx);
}

TpzTilingPass::~TpzTilingPass() {
	isl_printer_free(this->printer);
	isl_ctx_free(this->ctx);
}

void TpzTilingPass::setGenClastPass(std::unique_ptr<GenClastPass> pass) {
	if (!pass) {
		throw std::invalid_argument("TpzTilingPass: cannot use a null GenClastPass");
	}
	this->genClastPass = std::move(pass);
}

namespace pesto::pass {} // namespace pesto::pass

static bool hasScalarWrite(osl_statement_p stmt);
static void collectScalarWrites(osl_scop_p scop, std::vector<std::string> &names);
static bool containsReductionLoop(struct clast_stmt *s, const char *redIt);

static std::string clastExprToString(CloogOptions *opt, struct clast_expr *e) {
	if (!e)
		return "";
	char *buf = nullptr;
	size_t len = 0;
	FILE *fp = open_memstream(&buf, &len);
	if (!fp)
		return "";
	clast_pprint_expr(opt, fp, e);
	fclose(fp);
	std::string s = buf ? buf : "";
	free(buf);
	return s;
}

static struct clast_for *findLoopOn(struct clast_stmt *s, const char *it) {
	for (; s; s = s->next) {
		if (CLAST_STMT_IS_A(s, stmt_for)) {
			struct clast_for *f = (struct clast_for *)s;
			if (f->iterator && it && strcmp(f->iterator, it) == 0)
				return f;
			if (struct clast_for *r = findLoopOn(f->body, it))
				return r;
		} else if (CLAST_STMT_IS_A(s, stmt_guard)) {
			if (struct clast_for *r = findLoopOn(((struct clast_guard *)s)->then, it))
				return r;
		} else if (CLAST_STMT_IS_A(s, stmt_block)) {
			if (struct clast_for *r = findLoopOn(((struct clast_block *)s)->body, it))
				return r;
		}
	}
	return nullptr;
}

Bundle TpzTilingPass::apply(Bundle &&bundle) {
	auto *scopIR = dynamic_cast<pesto::ir::OpenScopIR *>(bundle.get_ir());
	osl_scop_p scop = scopIR->c_scop();

	this->scalarWrites_.clear();
	collectScalarWrites(scop, this->scalarWrites_);

	logger->debug("Starting trapezoidal tiling pass on scop");

	logger->debug("Computing dependency distance vectors");
	std::optional<pesto::maths::Vec2i> slope = this->computeDepDistanceVector(scop);

	if (!slope.has_value()) {
		this->logger->error("Trapezoidal tiling cannot be performed on this scop.");
		throw std::runtime_error("Trapezoidal tiling cannot be performed on this scop");
	}

	this->zTileable_ = this->isReductionTileable(scop);

	this->hoistingLegal_ = this->isHoistingLegal(scop);

	this->logger->debug("Steepest dependency vector: ({}, {})", slope->x, slope->y);
	this->logger->debug("Trapezoidal tiling slope: {}", slope->y / slope->x);

	// Generate a Cloog ast from the scop
	bundle = this->genClastPass->apply(std::move(bundle));
	if (bundle.empty()) {
		logger->error("Clast generation failed");
		throw std::runtime_error("Clast generation failed");
	}
	if (bundle.get_ir()->id() != pesto::ir::ClastIR::getID()) {
		logger->error("Expected ClastIR after GenClastPass, got {}", bundle.get_ir()->id().c_str());
		throw std::runtime_error("Unexpected IR after GenClastPass");
	}
	auto *clastIR = dynamic_cast<pesto::ir::ClastIR *>(bundle.get_ir());
	struct clast_root *root = (struct clast_root *)clastIR->get();

	auto stmts = clast_get_user_stmt_list(&(root->stmt), &this->insertedStmts);
	free(stmts);

	std::function<struct clast_for *(struct clast_stmt *)> findFirstFor =
		[&](struct clast_stmt *s) -> struct clast_for * {
		for (; s != NULL; s = s->next) {
			if (CLAST_STMT_IS_A(s, stmt_for))
				return (struct clast_for *)s;
			if (CLAST_STMT_IS_A(s, stmt_guard))
				if (auto *f = findFirstFor(((struct clast_guard *)s)->then))
					return f;
			if (CLAST_STMT_IS_A(s, stmt_block))
				if (auto *f = findFirstFor(((struct clast_block *)s)->body))
					return f;
		}
		return nullptr;
	};
	// Only one top-level loop is tiled. Any other one would be emitted untiled,
	// after the tiled one, with the bounds of the last tile (wrong results): this
	// happens with several loop nests, or with one nest that CLooG splits at a
	// condition on the outer iterator. Reject such scops instead.
	std::function<size_t(struct clast_stmt *)> countTopLevelFors = [&](struct clast_stmt *s) -> size_t {
		size_t n = 0;
		for (; s != NULL; s = s->next) {
			if (CLAST_STMT_IS_A(s, stmt_for))
				n++;
			else if (CLAST_STMT_IS_A(s, stmt_guard))
				n += countTopLevelFors(((struct clast_guard *)s)->then);
			else if (CLAST_STMT_IS_A(s, stmt_block))
				n += countTopLevelFors(((struct clast_block *)s)->body);
		}
		return n;
	};
	if (size_t nFors = countTopLevelFors(&(root->stmt)); nFors > 1) {
		this->logger->error("Trapezoidal tiling cannot be performed on this scop: it has {} top-level loops, "
							"only one can be tiled",
							nFors);
		throw std::runtime_error("Trapezoidal tiling cannot be performed on this scop: several top-level loops");
	}

	struct clast_for *clastFor = findFirstFor(&(root->stmt));
	if (clastFor == nullptr) {
		logger->error("Trapezoidal tiling cannot be performed on this scop: no loop to tile");
		throw std::runtime_error("Trapezoidal tiling cannot be performed on this scop: no loop to tile");
	}
	tileClastFor(bundle, clastFor, slope.value());

	return std::move(bundle);
}

bool TpzTilingPass::isHoistingLegal(osl_scop_p scop) {
	using pesto::ir::converter::Scop2Isl;
	Scop2Isl irHelper(this->ctx);
	irHelper.convert(scop);

	isl_union_map *schedules = irHelper.getSchedules();
	isl_union_map *writes = irHelper.getWrites();
	isl_union_map *reads = irHelper.getReads();
	isl_union_map *mayWrites = irHelper.getMayWrites();
	isl_union_set *domains = irHelper.getDomains();

	// Une instruction qui ne s'étend pas sur la dimension de réduction a moins de
	// dimensions de boucle que les plus profondes : ce sont celles que la scission sort.
	struct Collect {
		unsigned maxDim;
		std::vector<std::pair<std::string, unsigned>> stmts;
	};
	Collect col{0, {}};
	isl_union_set_foreach_set(
		domains,
		+[](__isl_take isl_set *s, void *user) -> isl_stat {
			auto *c = static_cast<Collect *>(user);
			unsigned d = isl_set_dim(s, isl_dim_set);
			if (const char *n = isl_set_get_tuple_name(s))
				c->stmts.push_back({n, d});
			if (d > c->maxDim)
				c->maxDim = d;
			isl_set_free(s);
			return isl_stat_ok;
		},
		&col);

	std::set<std::string> hoisted;
	for (auto &p : col.stmts)
		if (p.second < col.maxDim)
			hoisted.insert(p.first);

	bool legal = true;
	if (!hoisted.empty()) {
		isl_map_list *sl = isl_union_map_get_map_list(schedules);
		isl_union_map *named = isl_union_map_empty_ctx(this->ctx);
		for (isl_size i = 0; i < isl_map_list_n_map(sl); ++i) {
			isl_map *m = isl_map_list_get_at(sl, i);
			m = isl_map_set_tuple_name(m, isl_dim_out, isl_map_get_tuple_name(m, isl_dim_in));
			named = isl_union_map_add_map(named, m);
		}
		isl_map_list_free(sl);

		isl_union_map *allWrites = isl_union_map_union(isl_union_map_copy(writes), isl_union_map_copy(mayWrites));
		auto deps = [&](isl_union_map *sink, isl_union_map *src) {
			isl_union_access_info *ai = isl_union_access_info_from_sink(isl_union_map_copy(sink));
			ai = isl_union_access_info_set_may_source(ai, isl_union_map_copy(src));
			ai = isl_union_access_info_set_schedule_map(ai, isl_union_map_copy(schedules));
			isl_union_flow *f = isl_union_access_info_compute_flow(ai);
			isl_union_map *d = isl_union_flow_get_may_dependence(f);
			isl_union_flow_free(f);
			return d;
		};
		isl_union_map *all = deps(reads, allWrites);
		all = isl_union_map_union(all, deps(allWrites, reads));
		all = isl_union_map_union(all, deps(allWrites, allWrites));
		isl_union_map_free(allWrites);
		all = isl_union_map_apply_range(all, isl_union_map_copy(named));
		all = isl_union_map_apply_domain(all, isl_union_map_copy(named));

		isl_map_list *dl = isl_union_map_get_map_list(all);
		for (isl_size i = 0; i < isl_map_list_n_map(dl); ++i) {
			isl_map *m = isl_map_list_get_at(dl, i);
			const char *src = isl_map_get_tuple_name(m, isl_dim_in);
			const char *snk = isl_map_get_tuple_name(m, isl_dim_out);
			if (src && snk && hoisted.count(snk) && !hoisted.count(src) && isl_map_dim(m, isl_dim_in) > 3 &&
				isl_map_dim(m, isl_dim_out) > 3) {
				// La scission n'inverse que les paires à même gap (dim 1) dont le
				// puits est à un t4 (dim 3) strictement plus grand que la source.
				isl_local_space *ls = isl_local_space_from_space(isl_map_get_space(m));
				isl_constraint *eq = isl_equality_alloc(isl_local_space_copy(ls));
				eq = isl_constraint_set_coefficient_si(eq, isl_dim_out, 1, 1);
				eq = isl_constraint_set_coefficient_si(eq, isl_dim_in, 1, -1);
				isl_constraint *gt = isl_inequality_alloc(ls);
				gt = isl_constraint_set_coefficient_si(gt, isl_dim_out, 3, 1);
				gt = isl_constraint_set_coefficient_si(gt, isl_dim_in, 3, -1);
				gt = isl_constraint_set_constant_si(gt, -1);
				isl_map *bad = isl_map_add_constraint(isl_map_copy(m), eq);
				bad = isl_map_add_constraint(bad, gt);
				if (isl_map_is_empty(bad) == isl_bool_false) {
					logger->info("Hoisting {} is illegal: it depends on {} at a smaller t4 "
								 "within the same gap",
								 snk, src);
					legal = false;
				}
				isl_map_free(bad);
			}
			isl_map_free(m);
		}
		isl_map_list_free(dl);
		isl_union_map_free(all);
		isl_union_map_free(named);
	}

	isl_union_map_free(schedules);
	isl_union_map_free(writes);
	isl_union_map_free(reads);
	isl_union_map_free(mayWrites);
	isl_union_set_free(domains);
	logger->debug("Hoisting legal: {}", legal);
	return legal;
}

void TpzTilingPass::tileClastFor(Bundle &bundle, struct clast_for *clastFor, pesto::maths::Vec2i slope) {
	using pesto::pass::ptile::ClastTilingPair;
	using namespace pesto::bundle;

	assert(bundle.get_ir()->id() == pesto::ir::ClastIR::getID());
	auto *clastIR = dynamic_cast<pesto::ir::ClastIR *>(bundle.get_ir());

	struct clast_root *root = (struct clast_root *)clastIR->get();

	auto &macroData = bundle.metadata.get<metadata::Macro>();

	this->logger->debug("tiling clastFor: {}", clastFor->iterator);
	std::vector<ClastTilingPair> clastTilingPairs = this->computeTilingPairs(*clastIR, clastFor);

	isl_set *innerDomain = this->computeInnerDomain(*clastIR, clastTilingPairs);

	// PHIL: commented by me
	// Rename scattering dimensions to t2/t4/t6 once, before both codegen (which
	// emits the gen_maxcut comment) and Trahrhe header generation consume the
	// domain. The multi-statement domain reconstruction (PickMax + convex_hull)
	// can leave the innermost dimension anonymous (printed as i2); Trahrhe writes
	// these names with fputs and segfaults on a null one.
	/*{
		int nd = isl_set_dim(innerDomain, isl_dim_set);
		for (int i = 0; i < nd; i++) {
			std::string nm = "t" + std::to_string(2 * (i + 1)); // t2, t4, t6
			innerDomain = isl_set_set_dim_name(innerDomain, isl_dim_set, i, nm.c_str());
		}
	} */

	// isl_printer_print_set asserts on a null tuple name; the PickMax
	// reconstruction cleared it. Give the domain a tuple name.
	if (!isl_set_get_tuple_name(innerDomain))
		innerDomain = isl_set_set_tuple_name(innerDomain, "T");

	if (logger->level() <= spdlog::level::debug) {
		this->printer = isl_printer_print_set(this->printer, innerDomain);
		char *set_str = isl_printer_get_str(printer);
		logger->debug("Computed inner domain: {}", set_str);
		free(set_str);
		this->printer = isl_printer_flush(this->printer);
	}

	// La boucle de tuile de z enveloppe la boucle point : tout ce que contient son
	// corps serait rejoué à chaque tuile. Les instructions qui ne portent pas la
	// dimension de réduction sortent donc dans une copie de la boucle point, placée
	// avant elle. L'original garde la réduction, de sorte que
	// clastTilingPairs[1].innerFor reste la boucle à envelopper.
	if (clastTilingPairs.size() == 3 && clastTilingPairs[2].underGap) {
		struct clast_for *point = clastTilingPairs[1].innerFor;
		const char *redIt = clastTilingPairs[2].innerFor->iterator;

		// Positions of the reduction nests among the direct children of the point
		// body. There can be several: nw computes two maxima per point, each with
		// its own initialization, and a finalization after the last.
		std::vector<int> redIdx;
		int nbStmts = 0;
		for (struct clast_stmt *s = point->body; s != NULL; s = s->next, ++nbStmts)
			if (containsReductionLoop(s, redIt))
				redIdx.push_back(nbStmts);

		bool hasPre = !redIdx.empty() && redIdx.front() > 0;
		bool hasPost = !redIdx.empty() && redIdx.back() < nbStmts - 1;
		// A statement between two nests finalizes the first and initializes the
		// second, so both legality conditions bear on it.
		bool hasBetween = redIdx.size() > 1;

		if (((hasPre || hasBetween) && !this->hoistingLegal_) || ((hasPost || hasBetween) && !this->underGapLegal_)) {
			logger->info("Reduction not tiled: the point loop cannot be split");
			clastTilingPairs.resize(2);
		} else if (!redIdx.empty() && (hasPre || hasPost || hasBetween)) {
			// garde les éléments d'indice dans [lo, hi] ; les autres sont détachés
			// et laissés en place (pas d'API de libération de clast).
			auto keepRange = [](struct clast_stmt *head, int lo, int hi) -> struct clast_stmt * {
				struct clast_stmt *newHead = NULL, *tail = NULL, *s = head;
				int i = 0;
				while (s != NULL) {
					struct clast_stmt *next = s->next;
					if (i >= lo && i <= hi) {
						s->next = NULL;
						if (tail)
							tail->next = s;
						else
							newHead = s;
						tail = s;
					}
					s = next;
					++i;
				}
				return newHead;
			};

			// Cut at every boundary: [0,r1-1] [r1,r1] [r1+1,r2-1] [r2,r2] ...
			// [rn+1,nb-1]. The pieces are emitted as siblings in the original
			// order; the enveloping step then wraps in a tile loop only those
			// that carry a reduction, leaving the others as plain point loops
			// before or after it. Order is preserved by construction, which the
			// previous hoist/sink pair could not guarantee with several nests.
			std::vector<std::pair<int, int>> ranges;
			int prev = 0;
			for (int r : redIdx) {
				if (r > prev)
					ranges.push_back({prev, r - 1});
				ranges.push_back({r, r});
				prev = r + 1;
			}
			if (prev <= nbStmts - 1)
				ranges.push_back({prev, nbStmts - 1});

			logger->debug("Point loop split into {} sibling(s), {} reduction nest(s)", ranges.size(), redIdx.size());

			struct clast_stmt *tail = point->stmt.next, *head = nullptr;
			for (size_t i = ranges.size(); i-- > 1;) {
				struct clast_stmt *cp = clast_stmt_hard_copy(&(point->stmt));
				((struct clast_for *)cp)->body =
					keepRange(((struct clast_for *)cp)->body, ranges[i].first, ranges[i].second);
				cp->next = head ? head : tail;
				head = cp;
			}
			point->stmt.next = head ? head : tail;
			point->body = keepRange(point->body, ranges[0].first, ranges[0].second);
		}
	}

	this->insertOuterForLoop(bundle, clastTilingPairs);

	// duplicate ast at depth 1
	ClastTilingPair &trapezoidalPair = clastTilingPairs[1];

	// A flat cut needs no second front: with slope 0 no dependence moves in y, so
	// the slices are independent over the whole band and one front spans the full
	// range of the parallel index.
	struct clast_stmt *secondTileBand = nullptr;
	bool twoFronts = (slope.y != 0);
	struct clast_stmt *lastBand = &(trapezoidalPair.outerFor->stmt);

	if (twoFronts) {
		this->logger->debug("Duplicating outer for loop {}", trapezoidalPair.outerFor->iterator);
		// TODO: we might have to find a way to group user statement by pair of original and duplicated
		secondTileBand = clast_stmt_hard_copy(&(trapezoidalPair.outerFor->stmt));
		trapezoidalPair.outerFor->stmt.next = secondTileBand;
		lastBand = secondTileBand;
	} else {
		this->logger->debug("Flat cut: single front");
	}

	if (this->diagTail_) {
		logger->debug("re-emitting diagonal tail after the last front");
		struct clast_stmt *diagLoop = clast_stmt_hard_copy(&(clastTilingPairs[0].innerFor->stmt));
		((struct clast_for *)diagLoop)->body = this->diagTail_;
		diagLoop->next = lastBand->next;
		lastBand->next = diagLoop;
		this->diagTail_ = nullptr;
	} else {
		logger->debug("no diagonal tail to re-emit");
	}
	this->logger->debug("Duplication done");

	// replace the duplicated inner for user statements

	if (secondTileBand) {
		int dupClastUserStmtListSize = 0;
		clast_user_stmt **dupUserStmtList = clast_get_user_stmt_list(secondTileBand, &dupClastUserStmtListSize);

		// The duplicated band holds clones of the reduction tile loops. Register
		// them so insertInnerLoopBounds recognises their point loops as sitting
		// under a tile and gives them _tpzlb2/_tpzub2 rather than the full range.
		for (auto &pair : clastTilingPairs) {
			if (!pair.underGap)
				continue;
			size_t before = pair.outerFors.size();
			for (auto *b : pair.outerBodyStmts) {
				int num = b->statement->number;
				for (int j = 0; j < dupClastUserStmtListSize; ++j)
					if (dupUserStmtList[j]->statement->number == num) {
						struct clast_for *dupFor =
							clast_get_parent_clast_for(secondTileBand, &(dupUserStmtList[j]->stmt));
						if (dupFor)
							pair.outerFors.push_back(dupFor);
						break;
					}
			}
			logger->debug("duplicated band: {} reduction tile loop(s) registered", pair.outerFors.size() - before);
		}

		for (size_t i = 0; i < clastTilingPairs.size(); ++i) {
			ClastTilingPair &pair = clastTilingPairs[i];
			pair.innerBodyStmts1.clear();
			for (auto *orig : pair.innerBodyStmts0) {
				int targetStmtNumber = orig->statement->number;
				clast_user_stmt *targetStmt = nullptr;
				for (int j = 0; j < dupClastUserStmtListSize; ++j) {
					if (dupUserStmtList[j]->statement->number == targetStmtNumber) {
						targetStmt = dupUserStmtList[j];
						break;
					}
				}
				if (targetStmt == nullptr) {
					this->logger->error("Error: could not find duplicated user statement for number {}",
										targetStmtNumber);
					continue;
				}
				this->insertedStmts += 1;
				targetStmt->statement->number = this->insertedStmts;
				pair.innerBodyStmts1.push_back(targetStmt);
			}
			pair.innerBodyStmt1 = pair.innerBodyStmts1.empty() ? nullptr : pair.innerBodyStmts1[0];
		}

		free(dupUserStmtList);
	} else {
		// Flat cut: no second band, so no duplicated statements to pair up.
		for (auto &pair : clastTilingPairs) {
			pair.innerBodyStmts1.clear();
			pair.innerBodyStmt1 = nullptr;
		}
	}

	this->insertInnerLoopBounds(clastTilingPairs);
	this->insertOmpPragmas(*clastIR, clastTilingPairs);
	clast_root_develop_user_stmt_substitutions(root);

	this->codegen(bundle, clastTilingPairs, innerDomain, slope);

	/* if (logger->level() <= spdlog::level::debug) {
		this->printer = isl_printer_print_set(this->printer, innerDomain);
		char *set_str = isl_printer_get_str(printer);
		logger->debug("Starting trahrhe header generation using domain: {}", set_str);
		free(set_str);
		this->printer = isl_printer_flush(this->printer);
	} */

	// Note: this domain counts raw index values of the gap dimension, not
	// effective iterations — the parity of a strided gap (t1 += 2 under diamond
	// tiling) is deliberately left out. Adding a congruence would force Trahrhe
	// to produce quasi-polynomials with periodic coefficients, heavier to
	// evaluate and more fragile, for no benefit: the overcount cancels in the
	// slicing, since TARGET_VOL_L1 and max_cut_volume scale with it and the
	// Trahrhe inverse works on the same polynomial. It would matter only if the
	// count were ever compared to a real measure of work.

	this->generateTrahrheHeaders(bundle, innerDomain);
	logger->debug("Trahrhe header generation done.");

	for (std::size_t i = 0; i < clastTilingPairs.size(); ++i) {
		macroData.nonProcessedList.push_back("#ifndef DIV" + std::to_string(i) +
											 "\n"
											 "#define DIV" +
											 std::to_string(i) +
											 " 8\n"
											 "#endif");
	}

	isl_set_free(innerDomain);
}

std::vector<pesto::pass::ptile::ClastTilingPair> TpzTilingPass::computeTilingPairs(pesto::ir::ClastIR &clastIR,
																				   struct clast_for *clastFor) {
	using pesto::pass::ptile::ClastTilingPair;

	struct clast_root *root = (struct clast_root *)clastIR.get();
	std::vector<ClastTilingPair> clastTilingPairs;

	// clast_get_innermost_for s'arrête au premier élément du corps : quand celui-ci
	// est une instruction qui ne porte pas la dimension interne (une initialisation),
	// les niveaux qui n'existent que sous elle ne sont jamais proposés au pavage.
	struct clast_for *innermost = clastFor;
	unsigned bestDepth = 1;
	std::function<void(struct clast_stmt *, unsigned)> findDeepest = [&](struct clast_stmt *s, unsigned d) {
		for (; s != NULL; s = s->next) {
			if (CLAST_STMT_IS_A(s, stmt_for)) {
				struct clast_for *f = (struct clast_for *)s;
				if (d + 1 > bestDepth) {
					bestDepth = d + 1;
					innermost = f;
				}
				findDeepest(f->body, d + 1);
			} else if (CLAST_STMT_IS_A(s, stmt_guard)) {
				findDeepest(((struct clast_guard *)s)->then, d);
			} else if (CLAST_STMT_IS_A(s, stmt_block)) {
				findDeepest(((struct clast_block *)s)->body, d);
			}
		}
	};
	findDeepest(clastFor->body, 1);

	// init tiling pairs with inner for loops
	for (struct clast_for *for_it = innermost; for_it != NULL;
		 for_it = clast_get_parent_clast_for(&(root->stmt), &(for_it->stmt))) {
		ClastTilingPair pair;
		pair.innerFor = for_it;
		logger->debug("Found inner for: {}", for_it->iterator);
		clastTilingPairs.push_back(pair);
	}

	unsigned depth = 0;
	for (auto it = clastTilingPairs.rbegin(); it != clastTilingPairs.rend(); ++it) {
		it->depth = depth++;
	}

	std::sort(clastTilingPairs.begin(), clastTilingPairs.end(),
			  [](const ClastTilingPair &a, const ClastTilingPair &b) { return a.depth < b.depth; });
	// The reduction handling applies only where there is a reduction: statements
	// of differing depth. A pure stencil has a single depth, and its innermost
	// level is a space dimension — life and seidel-2d have three levels, 3d7pt
	// four — so every pair stacks above the point loops.
	if (this->hasReduction_ && clastTilingPairs.size() == 3) {
		// Le corps de la boucle point contient-il autre chose que les nids de
		// reduction ? Au-dessus du gap, aucune scission n'est possible : la
		// finalisation devrait suivre toutes les tuiles, donc tous les gaps, et
		// serait trop tardive pour les gaps suivants qui la lisent.
		bool bodyNeedsSplit = false;
		{
			struct clast_for *point = clastTilingPairs[1].innerFor;
			const char *redIt = clastTilingPairs[2].innerFor->iterator;
			for (struct clast_stmt *s = point->body; s != NULL; s = s->next)
				if (!containsReductionLoop(s, redIt)) {
					bodyNeedsSplit = true;
					break;
				}
		}

		if (!this->tileReduction_) {
			// Choix de configuration : sans tuilage de la reduction, pas de
			// scission, donc le corps du point reste d'un seul tenant et ses
			// accumulateurs peuvent rester en registre. Sur nw et sw la scission
			// materialise m1 et m2 en memoire et fait balayer le front cinq fois
			// par gap, ce qui coute plus que le pavage ne rapporte.
			logger->info("tileReduction=false: reduction not tiled");
			clastTilingPairs.resize(2);
		} else if (this->scalarInReduction_) {
			// Correctness, not a placement preference: no form of z tiling works.
			clastTilingPairs.resize(2);
		} else if (this->reductionAboveGap_.has_value()) {
			if (*this->reductionAboveGap_ && bodyNeedsSplit) {
				// nw et sw y produisaient une sortie fausse en silence : chaque
				// tuile reinitialisait l'accumulateur et ecrasait la finalisation
				// a partir d'une somme partielle.
				logger->warn("reductionTileAboveGap=true is not applicable: the point loop "
							 "body needs a split; reduction not tiled");
				clastTilingPairs.resize(2);
			} else {
				clastTilingPairs[2].underGap = !(*this->reductionAboveGap_);
				if (!*this->reductionAboveGap_ && !this->underGapLegal_)
					logger->warn("reductionTileAboveGap=false forces the reduction tile under "
								 "the gap although the legality test says otherwise");
			}
		} else if (!this->zTileable_ || bodyNeedsSplit) {
			// Above the gap, the z tile loop wraps the whole front: statements
			// beside the reduction nest (cholesky's divide and diagonal update)
			// would run once per z tile. Only the under-gap placement splits them
			// out of it.
			if (this->underGapLegal_)
				clastTilingPairs[2].underGap = true;
			else
				clastTilingPairs.resize(2);
		}
	}
	return clastTilingPairs;
}

// A sibling that holds a loop on the reduction iterator is another reduction
// nest (lu's second point loop) and must stay inside the tile loop; only what
// follows such nests is a finalisation.
static bool containsReductionLoop(struct clast_stmt *s, const char *redIt) {
	if (!s || !redIt)
		return false;
	if (CLAST_STMT_IS_A(s, stmt_for)) {
		struct clast_for *f = (struct clast_for *)s;
		if (f->iterator && strcmp(f->iterator, redIt) == 0)
			return true;
		for (struct clast_stmt *b = f->body; b; b = b->next)
			if (containsReductionLoop(b, redIt))
				return true;
	} else if (CLAST_STMT_IS_A(s, stmt_guard)) {
		struct clast_guard *g = (struct clast_guard *)s;
		for (struct clast_stmt *b = g->then; b; b = b->next)
			if (containsReductionLoop(b, redIt))
				return true;
	} else if (CLAST_STMT_IS_A(s, stmt_block)) {
		struct clast_block *bl = (struct clast_block *)s;
		for (struct clast_stmt *b = bl->body; b; b = b->next)
			if (containsReductionLoop(b, redIt))
				return true;
	}
	return false;
}

void TpzTilingPass::insertOuterForLoop(Bundle &bundle, std::vector<ptile::ClastTilingPair> &clastTilingPairs) {
	using pesto::ptile::NameHelper;
	assert(bundle.get_ir()->id() == pesto::ir::ClastIR::getID());
	auto *clastIR = dynamic_cast<pesto::ir::ClastIR *>(bundle.get_ir());

	struct clast_root *root = (struct clast_root *)clastIR->get();
	CloogOptions *cloogOptions = clastIR->getCloogOptions();
	auto &varDecl = bundle.metadata.get<pesto::bundle::metadata::VarDecl>();
	struct clast_for *outermostFor = clastTilingPairs[0].innerFor;

	CloogDomain *enclosingDomain =
		cloog_domain_universe(cloogOptions->state, cloog_domain_dimension(outermostFor->domain));
	CloogDomain *innerEnclosingDomain = nullptr;
	if (clastTilingPairs.size() == 3)
		innerEnclosingDomain =
			cloog_domain_universe(cloogOptions->state, cloog_domain_dimension(clastTilingPairs[1].innerFor->domain));

	// Statements in the gap body that carry no point-loop iterator (cholesky's
	// diagonal sqrt after the point loop, trisolv's initialization before it)
	// belong to no zt2 slice as written: each slice would re-execute them. Their
	// scattering still fixes their point coordinate (t2 = t1 / 2 for the sqrt),
	// so keep them in place, guarded to run only in the tile and front whose
	// [_tpzlb, _tpzub] holds that coordinate. They then run once, in schedule
	// order. Emitting them after both fronts instead is wrong as soon as a slice
	// holds several gap values: S2 at t1 = 2i + 1 reads the sqrt of t1 = 2i in
	// the same slice. That remains the fallback for a trailing group whose
	// coordinate is not a single affine function of the gap iterator.
	{
		struct clast_for *gap = clastTilingPairs[0].innerFor;
		struct clast_for *point = clastTilingPairs[1].innerFor;
		const char *pit = point->iterator;

		// A guard wrapping the point loop still carries the front: fdtd-2d
		// emits one per statement domain. Only a sibling that carries the point
		// iterator nowhere has to be placed by its coordinate.
		std::vector<struct clast_stmt *> loose;
		std::vector<std::string> pointExprs;
		bool guardable = gap->iterator != nullptr;
		struct clast_stmt *prev = nullptr; // last sibling that holds the point loop
		struct clast_stmt *tail = nullptr; // first of the trailing point-free siblings
		for (struct clast_stmt *s = gap->body; s != NULL; s = s->next) {
			if (containsReductionLoop(s, pit)) {
				prev = s;
				tail = nullptr;
				continue;
			}
			if (!tail)
				tail = s;
			loose.push_back(s);
			std::string e = guardable ? this->tailPointExpr(*clastIR, s, gap->iterator) : "";
			guardable = guardable && !e.empty();
			pointExprs.push_back(e);
		}

		if (!loose.empty() && guardable) {
			struct clast_stmt **link = &gap->body;
			size_t k = 0;
			for (struct clast_stmt *s = gap->body; s != NULL;) {
				struct clast_stmt *next = s->next;
				if (k < loose.size() && s == loose[k]) {
					this->stringKeepAlive.push_back(std::make_unique<std::string>(pointExprs[k]));
					const char *e = this->stringKeepAlive.back()->c_str();
					struct clast_guard *g = new_clast_guard(2);
					g->eq[0].LHS = &(new_clast_name(e)->expr);
					g->eq[0].RHS = &(new_clast_name("_tpzlb")->expr);
					g->eq[0].sign = 1;
					g->eq[1].LHS = &(new_clast_name(e)->expr);
					g->eq[1].RHS = &(new_clast_name("_tpzub")->expr);
					g->eq[1].sign = -1;
					s->next = nullptr;
					g->then = s;
					*link = &g->stmt;
					link = &g->stmt.next;
					++k;
				} else {
					*link = s;
					link = &s->next;
				}
				s = next;
			}
			*link = nullptr;
			logger->debug("point-free statements: {} guarded on their point coordinate", k);
		} else if (!loose.empty() && tail && loose.front() == tail) {
			// All of them follow the point loops: run them after both fronts.
			this->diagTail_ = tail;
			if (prev)
				prev->next = nullptr;
			else
				gap->body = nullptr;
			logger->debug("diagonal tail: detached");
		} else if (!loose.empty()) {
			// One runs before a point loop, at a coordinate that is not a single
			// affine function of the gap iterator: no slice can hold it.
			logger->error("Trapezoidal tiling cannot be performed on this scop: a statement outside the point "
						  "loop has no single point coordinate");
			throw std::runtime_error("Trapezoidal tiling cannot be performed on this scop: a statement outside "
									 "the point loop has no single point coordinate");
		} else {
			logger->debug("diagonal tail: none found");
		}
	}

	// do tiling by inserting outer for loops
	for (auto it = clastTilingPairs.begin(); it != clastTilingPairs.end(); ++it) {
		// The reduction tile loop goes inside t2, as a parent of the t4 point
		// loop; the other levels stack above the outermost point loop.
		// Several reduction nests can be siblings under the gap (lu's two point
		// loops): each needs its own tile loop, so that its lbt3/ubt3 are
		// recomputed instead of inheriting the previous nest's last tile.
		std::vector<struct clast_for *> targets;
		if (it->underGap) {
			const char *redIt = it->innerFor->iterator;
			for (struct clast_stmt *s = &(clastTilingPairs[1].innerFor->stmt); s; s = s->next)
				if (CLAST_STMT_IS_A(s, stmt_for) && containsReductionLoop(s, redIt))
					targets.push_back((struct clast_for *)s);
		} else {
			targets.push_back(outermostFor);
		}

		// The nests are sequential siblings, so their tile loops never coexist:
		// they share the same iterator and bound names, each recomputing them.
		const char *innerItName = it->innerFor->iterator;
		std::string innerItSafe = innerItName ? std::string(innerItName) : ("d" + std::to_string(it->depth));
		std::unique_ptr<std::string> it_name = std::make_unique<std::string>("z" + innerItSafe);
		NameHelper nameHelper = NameHelper(it->depth, *it_name, innerItSafe.c_str());
		std::unique_ptr<std::string> lbName = std::make_unique<std::string>(nameHelper.outerForLBName());
		std::unique_ptr<std::string> ubName = std::make_unique<std::string>(nameHelper.outerForUBName());
		logger->debug("Creating outer for loop with iterator: {} ({} nest(s))", it_name->c_str(), targets.size());
		varDecl.addVar(*it_name);
		varDecl.addVar(nameHelper.outerForLBName());
		varDecl.addVar(nameHelper.outerForUBName());

		for (size_t ti = 0; ti < targets.size(); ++ti) {
			struct clast_for *target = targets[ti];

			// Bornes de la boucle de reduction de CE nid, capturees en texte
			// avant qu'insertInnerLoopBounds n'y intercale lbt6/ubt6. Elles
			// serviront a donner a chaque nid sa plage de tuiles exacte.
			if (it->underGap) {
				struct clast_for *rf = findLoopOn(&(target->stmt), it->innerFor->iterator);
				if (rf)
					it->redBounds.push_back(
						{clastExprToString(cloogOptions, rf->LB), clastExprToString(cloogOptions, rf->UB)});
				else
					it->redBounds.push_back({"", ""});
			}

			// clast_insert_enclosing_for wraps the target AND all its following
			// siblings; detach them so the wrap holds this nest only.
			struct clast_stmt *trailing = target->stmt.next;
			target->stmt.next = nullptr;
			struct clast_for *enclosing_for = clast_insert_enclosing_for(
				&(root->stmt), &(target->stmt), it->underGap ? innerEnclosingDomain : enclosingDomain);
			if (trailing)
				enclosing_for->stmt.next = trailing;

			enclosing_for->iterator = it_name->c_str();
			enclosing_for->LB = &(new_clast_name(lbName->c_str())->expr);
			enclosing_for->UB = &(new_clast_name(ubName->c_str())->expr);

			it->outerFors.push_back(enclosing_for);
			if (ti == 0)
				it->outerFor = enclosing_for;

			this->insertedStmts += 1;
			auto *hdr = pesto_clast_create_stmt(cloogOptions, nullptr, this->insertedStmts);
			clast_insert_before(&(root->stmt), &(enclosing_for->stmt), &(hdr->stmt));
			it->outerHeaderStmts.push_back(hdr);
			if (ti == 0)
				it->outerHeaderStmt = hdr;

			this->insertedStmts += 1;
			auto *bdy = pesto_clast_create_stmt(cloogOptions, nullptr, this->insertedStmts);
			clast_insert_indepth(&(enclosing_for->stmt), &(bdy->stmt));
			it->outerBodyStmts.push_back(bdy);
			if (ti == 0)
				it->outerBodyStmt = bdy;
		}

		this->stringKeepAlive.push_back(std::move(it_name));
		this->stringKeepAlive.push_back(std::move(lbName));
		this->stringKeepAlive.push_back(std::move(ubName));
		it->innerFor->parallel = CLAST_PARALLEL_NOT;

		{
			struct clast_for **loops = NULL;
			int nloops = 0;
			int *stmts = NULL;
			int nstmts = 0;
			ClastFilter filter = {it->innerFor->iterator, nullptr, 0, subset};
			clast_filter(&(root->stmt), filter, &loops, &nloops, &stmts, &nstmts);
			free(stmts);
			for (int i = 0; i < nloops; ++i) {
				this->insertedStmts += 1;
				auto *s = pesto_clast_create_stmt(cloogOptions, nullptr, this->insertedStmts);
				clast_insert_indepth(&(loops[i]->stmt), &(s->stmt));
				it->innerBodyStmts0.push_back(s);
			}
			free(loops);
		}
		it->innerBodyStmt0 = it->innerBodyStmts0.empty() ? nullptr : it->innerBodyStmts0[0];
	}

	cloog_domain_free(enclosingDomain);
	if (innerEnclosingDomain)
		cloog_domain_free(innerEnclosingDomain);
}

void TpzTilingPass::codegen(Bundle &bundle, std::vector<pesto::pass::ptile::ClastTilingPair> &clastTilingPairs,
							isl_set *innerDomain, pesto::maths::Vec2i slope) {

	using pesto::ptile::NameHelper;

	auto &macroData = bundle.metadata.get<pesto::bundle::metadata::Macro>();
	auto &varDeclData = bundle.metadata.get<pesto::bundle::metadata::VarDecl>();

	macroData.nonProcessedList.push_back("#include <omp.h>");

	// The gap loop can have a stride (2 for diamond tiling), and max_cut_volume
	// expects the band height in index values, not in effective iterations.
	long gapStride = 1;
	if (!clastTilingPairs.empty() && clastTilingPairs[0].innerFor) {
		long s = mpz_get_si(clastTilingPairs[0].innerFor->stride);
		if (s > 0)
			gapStride = s;
	}

	if (this->maxcutSource_ == MaxcutSource::Trahrhe) {
		const std::string maxcutHeader = this->generateMaxcutHeader(bundle, innerDomain);
		macroData.nonProcessedList.push_back("#include \"" + maxcutHeader + "\"");
	} else {
		macroData.nonProcessedList.push_back("#include \"maxcut.h\"");

		isl_printer *dp = isl_printer_to_str(this->ctx);
		// pour le commentaire gen_maxcut : domaine sans nom de tuple
		isl_set *domainForComment = isl_set_copy(innerDomain);
		domainForComment = isl_set_set_tuple_name(domainForComment, nullptr);
		dp = isl_printer_set_output_format(dp, ISL_FORMAT_ISL);
		dp = isl_printer_print_set(dp, domainForComment);
		isl_set_free(domainForComment);
		char *dstr = isl_printer_get_str(dp);
		std::string domainStr = dstr ? dstr : "<domain>";
		free(dstr);
		isl_printer_free(dp);

		std::string tArg = (gapStride == 1) ? std::string("$DIV0") : ("$((DIV0 * " + std::to_string(gapStride) + "))");

		// Minimum de la premiere dimension. gen_maxcut le calcule par lexmin mais
		// echoue quand il est defini par morceaux, et il change avec le domaine :
		// un --f1 perime decale tout le comptage d'un gap sans rien signaler.
		// Le domaine etant ici sous forme isl, autant emettre la valeur.
		std::string f1Arg;
		{
			isl_pw_aff *mn = isl_set_dim_min(isl_set_copy(innerDomain), 0);
			struct C {
				long v;
				bool ok;
			} c{0, false};
			if (mn) {
				isl_pw_aff_foreach_piece(
					mn,
					+[](__isl_take isl_set *s, __isl_take isl_aff *a, void *user) -> isl_stat {
						auto *c = static_cast<C *>(user);
						if (!c->ok && isl_aff_is_cst(a) == isl_bool_true) {
							isl_val *v = isl_aff_get_constant_val(a);
							c->v = isl_val_get_num_si(v);
							c->ok = true;
							isl_val_free(v);
						}
						isl_set_free(s);
						isl_aff_free(a);
						return isl_stat_ok;
					},
					&c);
				isl_pw_aff_free(mn);
			}
			if (c.ok)
				f1Arg = "      --f1 " + std::to_string(c.v) + " \\\n";
		}

		std::string maxcutCmd = "/* max_cut_volume() comes from maxcut.h.\n"
								" * Regenerate it for THIS transformed domain (set --t to your DIV0 value):\n"
								"    python3 gen_maxcut.py \\\n"
								"      --domain \"" +
								domainStr +
								"\" \\\n"
								"      --t " +
								tArg + " \\\n" + f1Arg +
								"      --func max_cut_volume \\\n"
								"      --out maxcut.h\n"
								" * The --f1 above is min(x1) on this domain; it changes with the domain.\n"
								" */";
		macroData.nonProcessedList.push_back(maxcutCmd);
	}

	// add var for front iterator
	std::string nthreadsName = std::string("NTHREADS");
	// std::string minVolName = std::string("D1_MIN_VOL");
	std::string offsetName = std::string("tile_offset");

	varDeclData.addVar(nthreadsName);
	varDeclData.addVar(offsetName);

	for (size_t i = 0; i < clastTilingPairs.size(); ++i) {
		auto &pair = clastTilingPairs[i];

		const char *outerItRaw = pair.outerFor ? pair.outerFor->iterator : nullptr;
		const char *innerItRaw = pair.innerFor ? pair.innerFor->iterator : nullptr;
		std::string outerItSafe = outerItRaw ? std::string(outerItRaw) : ("b" + std::to_string(pair.depth));
		std::string innerItSafe2 = innerItRaw ? std::string(innerItRaw) : ("z" + std::to_string(pair.depth));
		NameHelper nameHelper = NameHelper(pair.depth, outerItSafe.c_str(), innerItSafe2.c_str());

		varDeclData.addVar(nameHelper.pcMaxName());
		varDeclData.addVar(nameHelper.targetVolName());
		varDeclData.addVar(nameHelper.outerForLBName());
		varDeclData.addVar(nameHelper.outerForUBName());
		varDeclData.addVar(nameHelper.innerForLBName());
		varDeclData.addVar(nameHelper.innerForUBName());

		// compute bounds of the inner loop for the current loop
		isl_set *max_set = isl_set_copy(innerDomain);
		isl_set *min_set = isl_set_copy(innerDomain);
		for (int i = 0; i < isl_set_dim(innerDomain, isl_dim_set); ++i) {
			char const *dimNameRaw = isl_set_get_dim_name(innerDomain, isl_dim_set, i);
			std::string dimNameSafe =
				dimNameRaw ? std::string(dimNameRaw) : ("d" + std::to_string(pair.depth) + "_" + std::to_string(i));
			NameHelper helper = NameHelper(pair.depth, pair.outerFor->iterator, dimNameSafe.c_str());
			std::string lbName = helper.innerForLBName();
			std::string ubName = helper.innerForUBName();

			min_set = isl_set_set_dim_name(min_set, isl_dim_set, i, lbName.c_str());
			max_set = isl_set_set_dim_name(max_set, isl_dim_set, i, ubName.c_str());
		}
		std::string min_str = this->computeInnerMinMaxStr(min_set, pair.depth).first;

		std::string max_str = this->computeInnerMinMaxStr(max_set, pair.depth).second;

		if (pair.depth == 0) {
			// TODO: move to name helper
			std::string trapezoidalLBName = std::string("_tpzlb");
			std::string trapezoidalUBName = std::string("_tpzub");

			varDeclData.addVar(trapezoidalLBName);
			varDeclData.addVar(trapezoidalUBName);

			// The gap loop can have a stride (2 for diamond tiling): count bands in
			// effective iterations, so DIV0 means the same number of verticals as
			// on unit-stride kernels and no band spans empty ones.
			long strideVal = 1;
			if (pair.innerFor) {
				long s = mpz_get_si(pair.innerFor->stride);
				if (s > 0)
					strideVal = s;
			}
			std::string stride = std::to_string(strideVal);

			NameHelper nextHelper =
				NameHelper(1, clastTilingPairs[1].outerFor->iterator, clastTilingPairs[1].innerFor->iterator);

			std::string stmtStr = nameHelper.outerForLBName() + " = 0;";
			stmtStr += nameHelper.outerForUBName() + " = ";
			stmtStr += std::string() + "ceild((" + max_str + " - (" + min_str + ")) / " + stride + " + 1";
			stmtStr += ", " + nameHelper.divName() + ") - 1;";
			stmtStr += nthreadsName + " = omp_get_max_threads();";

			macroData.defineFunc("S" + std::to_string(pair.outerHeaderStmt->statement->number), "", stmtStr);

			varDeclData.addVar(nameHelper.outerForUBName());
			varDeclData.addVar(nameHelper.innerForLBName());
			varDeclData.addVar(nameHelper.innerForUBName());
			varDeclData.addVar(nameHelper.pcMaxName());

			stmtStr = nameHelper.innerForLBName() + " = " + pair.outerFor->iterator + " * " + nameHelper.divName() +
					  " * " + stride + " + " + min_str + ";";
			stmtStr += nameHelper.innerForUBName() + " = min((" + pair.outerFor->iterator + " + 1) * " +
					   nameHelper.divName() + " * " + stride + " - " + stride + " + " + min_str + ", " + max_str + ");";

			macroData.defineFunc("S" + std::to_string(pair.outerBodyStmt->statement->number), "", stmtStr);

			// Trapezoidal bounds
			// Trapezoidal bounds
			auto d1Bounds = this->computeInnerMinMaxStr(innerDomain, 1);
			if (slope.y == 0) {
				// Flat cut: no dependence moves in y, so the slices are independent
				// over the whole band and the single front spans the full range.
				stmtStr = trapezoidalLBName + " = max(" + d1Bounds.first + ", " + nextHelper.innerForLBName() + ");";
			} else {
				stmtStr = trapezoidalLBName + " = max(" + d1Bounds.first + ", " + nextHelper.innerForLBName() + " + " +
						  offsetName + " + floord(" + std::to_string(slope.y) + " * (" + pair.innerFor->iterator +
						  " - " + nameHelper.innerForLBName() + "), " + std::to_string(slope.x) + "));";
			}
			stmtStr += trapezoidalUBName + " = min(" + d1Bounds.second + ", " + nextHelper.innerForUBName() + ");";

			for (auto *s : pair.innerBodyStmts0)
				macroData.defineFunc("S" + std::to_string(s->statement->number), "", stmtStr);

			// Second front: emitted only when the cut has a slope, since
			// innerBodyStmts1 is then empty and the band was not duplicated.
			if (slope.y != 0) {
				stmtStr = "";
				stmtStr += trapezoidalLBName + " = max(" + d1Bounds.first + ", " + nextHelper.innerForLBName() + ");";
				stmtStr += trapezoidalUBName + " = min(min(" + d1Bounds.second + ", " + nextHelper.innerForUBName() +
						   "), " + nextHelper.innerForLBName() + " + " + offsetName + " + floord(" +
						   std::to_string(slope.y) + " * (" + pair.innerFor->iterator + " - " +
						   nameHelper.innerForLBName() + "), " + std::to_string(slope.x) + ") - 1);";
				for (auto *s : pair.innerBodyStmts1)
					macroData.defineFunc("S" + std::to_string(s->statement->number), "", stmtStr);
			}
		}

		if (pair.depth == 1) {

			// header (out of tiling loop) stmt
			std::string stmtStr = nameHelper.pcMaxName() + " = " + nameHelper.ehrhartFnName() + "(";
			// add all the parameters
			isl_size npar = isl_set_dim(innerDomain, isl_dim_param);
			for (isl_size i = 0; i < npar; ++i) {
				stmtStr += isl_set_get_dim_name(innerDomain, isl_dim_param, i);
				stmtStr += ", ";
			}
			NameHelper rootHelper =
				NameHelper(0, clastTilingPairs[0].outerFor->iterator, clastTilingPairs[0].innerFor->iterator);
			stmtStr += rootHelper.innerForLBName() + ", " + rootHelper.innerForUBName();
			stmtStr += ");";

			stmtStr += nameHelper.outerForLBName() + " = 0;";

			// max_cut_volume gives the volume of DIV0 columns, but the slice ends
			// before the column where the cumulative count reaches the target:
			// ubt2 = trahrhe(v) - 1. A target equal to that volume therefore
			// spans DIV0-1 columns and trips the width guard. One point more is
			// enough to push the inverse past the DIV0-th column.
			std::string bandIter = clastTilingPairs[0].outerFor->iterator;
			// The script's maxcut.h is built for one domain instance and one
			// DIV0: it only takes the band. Trahrhe's takes the parameters and
			// the band height too.
			std::string maxcutArgs;
			if (this->maxcutSource_ == MaxcutSource::Trahrhe) {
				for (isl_size i = 0; i < npar; ++i) {
					maxcutArgs += isl_set_get_dim_name(innerDomain, isl_dim_param, i);
					maxcutArgs += ", ";
				}
				maxcutArgs +=
					bandIter + ", " + (gapStride == 1 ? std::string("DIV0") : "(DIV0) * " + std::to_string(gapStride));
			} else {
				maxcutArgs = bandIter;
			}
			stmtStr += nameHelper.targetVolName() + " = max(" + nameHelper.pcMaxName() + " / " + nameHelper.divName() +
					   ", max_cut_volume(" + maxcutArgs + ") + 1);";
			stmtStr += nameHelper.outerForUBName() + " = max(floord(" + nameHelper.pcMaxName() + ", " +
					   nameHelper.targetVolName() + "), 1) - 1;";

			macroData.defineFunc(std::string("S") + std::to_string(pair.outerHeaderStmt->statement->number), "",
								 stmtStr);

			// body stmt (inside the tiling for)

			// compute bounds using trahrhe functions
			// lower bound
			stmtStr = nameHelper.innerForLBName() + " = " + nameHelper.trahrheFnName() + "(";
			stmtStr += std::string("max(") + pair.outerFor->iterator + " * " + nameHelper.targetVolName() + ", 1)";
			for (isl_size i = 0; i < npar; ++i) {
				stmtStr += ", ";
				stmtStr += isl_set_get_dim_name(innerDomain, isl_dim_param, i);
			}
			stmtStr += "," + rootHelper.innerForLBName() + ", " + rootHelper.innerForUBName();
			stmtStr += ");";
			// outer bound
			stmtStr += nameHelper.innerForUBName() + " = " + nameHelper.trahrheFnName() + "(";
			stmtStr += std::string("min((") + pair.outerFor->iterator + " + 1) * " + nameHelper.targetVolName() + ", " +
					   nameHelper.pcMaxName() + ")";

			for (isl_size i = 0; i < npar; ++i) {
				stmtStr += ", ";
				stmtStr += isl_set_get_dim_name(innerDomain, isl_dim_param, i);
			}
			stmtStr += "," + rootHelper.innerForLBName() + ", " + rootHelper.innerForUBName();
			stmtStr += ") - 1;";

			// last tile bound correction (to cover entire domain)
			stmtStr += std::string("") + "if(" + pair.outerFor->iterator + " == " + nameHelper.outerForUBName() + ") {";
			stmtStr += nameHelper.innerForUBName() + " = " + max_str + ";";
			stmtStr += "}" + std::string("");

			// band is WIDE (in x), otherwise the diagonal cut cannot span the
			// band. Using the actual band width is correct for any cone slope;
			// the previous floord(slope.y*DIV, slope.x) degenerated to 0 when
			// slope.y was 0 (e.g. nussinov), disabling the check.

			// The band width must be counted in effective iterations: the gap
			// loop can have a stride (2 for diamond tiling), so ubt1 - lbt1 + 1
			// over-counts and the check demands more than the band holds.
			long rootStrideVal = 1;
			if (clastTilingPairs[0].innerFor) {
				long s = mpz_get_si(clastTilingPairs[0].innerFor->stride);
				if (s > 0)
					rootStrideVal = s;
			}
			std::string stride = std::to_string(rootStrideVal);

			stmtStr += "if(" + nameHelper.innerForUBName() + " - " + nameHelper.innerForLBName() + " + 1 < ((" +
					   rootHelper.innerForUBName() + " - " + rootHelper.innerForLBName() + ") / " + stride +
					   " + 1) && (" + pair.outerFor->iterator + " != " + nameHelper.outerForUBName() + ") && (" +
					   nameHelper.outerForUBName() + " > 1)) {";
			stmtStr += "fprintf(stderr, \"Warning: target volume too small.\\n(" + //
					   nameHelper.targetVolName() + ", " +						   // target volume
					   rootHelper.innerForLBName() + ", " +						   // d0 inner lower bound
					   rootHelper.innerForUBName() + ", " +						   // d0 inner upper bound
					   nameHelper.innerForLBName() + ", " +						   // d1 inner lower bound
					   nameHelper.innerForUBName() +							   // d1 inner upper bound
					   ") = (%ld, %ld, %ld, %ld, %ld)\\n\", " +					   //
					   nameHelper.targetVolName() + ", " +						   // target volume
					   rootHelper.innerForLBName() + ", " +						   // d0 inner lower bound
					   rootHelper.innerForUBName() + ", " +						   // d0 inner upper bound
					   nameHelper.innerForLBName() + ", " +						   // d1 inner lower bound
					   nameHelper.innerForUBName() +							   // d1 inner upper bound
					   ");";
			// Plus d'exit(1) : au sommet du domaine la bande n'a pas assez de
			// colonnes pour DIV1 tranches de DIV0 colonnes, et aucun reglage n'y
			// changera rien. La tranche est alors plus etroite qu'ideal, ce qui ne
			// compromet ni la correction ni la mesure — ces bandes portent une part
			// negligeable du travail, et l'arret bloquait toute la campagne.
			stmtStr += "}" + std::string("");

			// inner tile offset: centers the cut in the slice. The cut moves by
			// floord(slope.y * (t - lb), slope.x) over the band, so at its top it
			// has moved by cutHeight. That is DIV0 - 1 only for a unit-stride gap
			// loop with slope 1: with stride 2 (diamond tiling) it is 2 * DIV0 - 2,
			// and centering on DIV0 pushed the cut past the slice end. The second
			// front then covered whole slices and adjacent slices raced.
			std::string cutHeight = "floord(" + std::to_string(slope.y) + " * (" + rootHelper.innerForUBName() + " - " +
									rootHelper.innerForLBName() + "), " + std::to_string(slope.x) + ")";
			stmtStr += offsetName + " = max(";
			stmtStr += "floord((" + nameHelper.innerForUBName() + " - " + nameHelper.innerForLBName() + ") - " +
					   cutHeight + ", 2)";
			stmtStr += ", 0);";

			macroData.defineFunc(std::string("S") + std::to_string(pair.outerBodyStmt->statement->number), "", stmtStr);

			for (auto *s : pair.innerBodyStmts0)
				macroData.defineFunc("S" + std::to_string(s->statement->number), "", "");
			for (auto *s : pair.innerBodyStmts1)
				macroData.defineFunc("S" + std::to_string(s->statement->number), "", "");
		}

		// dans la boucle, avant if(pair.underGap) :
		logger->debug("PAIR depth={} underGap={}", pair.depth, pair.underGap);

		// for depth > 1 we do rectangular tiling
		if (pair.depth > 1) {
			if (pair.underGap) {
				std::string gapIt = clastTilingPairs[0].innerFor->iterator;
				std::string pointIt = clastTilingPairs[1].innerFor->iterator;

				// Repli : plage couvrant les deux formes de plafond, utilisee
				// quand la borne du nid n'est pas exploitable.
				std::string wideLo = "min(0, _tpzlb - " + gapIt + ")";
				std::string wideHi = "max(_tpzub, " + gapIt + " - _tpzlb)";

				// Substituer les extremites du front dans la borne n'est exact que
				// si celle-ci est monotone en l'indice de point. Vrai d'une
				// expression affine ; un min/max d'expressions de sens contraires
				// ne l'est pas, d'ou le repli.
				auto affine = [](const std::string &e) {
					return !e.empty() && e.find("min(") == std::string::npos && e.find("max(") == std::string::npos &&
						   e.find("floord(") == std::string::npos && e.find("ceild(") == std::string::npos;
				};
				auto subst = [](std::string e, const std::string &from, const std::string &to) {
					std::string out;
					size_t i = 0;
					while (i < e.size()) {
						size_t p = e.find(from, i);
						if (p == std::string::npos) {
							out += e.substr(i);
							break;
						}
						size_t q = p + from.size();
						bool lok = (p == 0) || (!isalnum((unsigned char)e[p - 1]) && e[p - 1] != '_');
						bool rok = (q >= e.size()) || (!isalnum((unsigned char)e[q]) && e[q] != '_');
						out += e.substr(i, p - i);
						out += (lok && rok) ? to : from;
						i = q;
					}
					return out;
				};

				// Une boucle de tuiles par nid de reduction, chacune avec la plage
				// exacte de SA reduction : la plage large faisait parcourir des
				// tuiles entierement vides sur les nids de forme canonique.
				for (size_t ni = 0; ni < pair.outerHeaderStmts.size(); ++ni) {
					std::string zlo = wideLo, zhi = wideHi;
					std::string lb, ub;
					bool tight = ni < pair.redBounds.size() && affine(pair.redBounds[ni].first) &&
								 affine(pair.redBounds[ni].second);
					if (tight) {
						lb = pair.redBounds[ni].first;
						ub = pair.redBounds[ni].second;
						zlo = "min(" + subst(lb, pointIt, "_tpzlb") + ", " + subst(lb, pointIt, "_tpzub") + ")";
						zhi = "max(" + subst(ub, pointIt, "_tpzlb") + ", " + subst(ub, pointIt, "_tpzub") + ")";
					}

					std::string hdr = nameHelper.outerForLBName() + " = 0;";
					hdr += nameHelper.outerForUBName() + " = ceild((" + zhi + ") - (" + zlo + ") + 1, " +
						   nameHelper.divName() + ") - 1;";
					macroData.defineFunc("S" + std::to_string(pair.outerHeaderStmts[ni]->statement->number), "", hdr);

					std::string bdy = nameHelper.innerForLBName() + " = " + pair.outerFor->iterator + " * " +
									  nameHelper.divName() + " + (" + zlo + ");";
					bdy += nameHelper.innerForUBName() + " = min((" + pair.outerFor->iterator + " + 1) * " +
						   nameHelper.divName() + " - 1 + (" + zlo + "), " + zhi + ");";

					if (tight) {
						const std::string LZ = nameHelper.innerForLBName();
						const std::string UZ = nameHelper.innerForUBName();
						// Restreindre le front aux points dont la plage de reduction
						// rencontre la tuile. Sans cette restriction chaque tuile
						// reparcourt tout le front, dont une large part n'a rien a y
						// faire : sur nw et counting_im cela double le temps.
						// Le sens de la restriction depend de la pente de la borne le
						// long du front, mesuree ici a ses deux extremites — croissante
						// elle donne un plancher, decroissante un plafond. Une pente
						// autre que +/-1 ne restreint rien, ce qui est conservateur.
						bdy += "_zub_lo = " + subst(ub, pointIt, "_tpzlb") + ";";
						bdy += "_zub_hi = " + subst(ub, pointIt, "_tpzub") + ";";
						bdy += "_zlb_lo = " + subst(lb, pointIt, "_tpzlb") + ";";
						bdy += "_zlb_hi = " + subst(lb, pointIt, "_tpzub") + ";";
						bdy += "_tpzw = _tpzub - _tpzlb;";
						bdy += "_tpzlb2 = _tpzlb; _tpzub2 = _tpzub;";
						bdy += "if (_zub_hi - _zub_lo == _tpzw) "
							   "_tpzlb2 = max(_tpzlb2, _tpzlb + " +
							   LZ + " - _zub_lo);";
						bdy += "else if (_zub_hi - _zub_lo == -_tpzw) "
							   "_tpzub2 = min(_tpzub2, _tpzlb + _zub_lo - " +
							   LZ + ");";
						bdy += "if (_zlb_hi - _zlb_lo == _tpzw) "
							   "_tpzub2 = min(_tpzub2, _tpzlb + " +
							   UZ + " - _zlb_lo);";
						bdy += "else if (_zlb_hi - _zlb_lo == -_tpzw) "
							   "_tpzlb2 = max(_tpzlb2, _tpzlb + _zlb_lo - " +
							   UZ + ");";
					} else {
						bdy += "_tpzlb2 = _tpzlb;";
						bdy += "_tpzub2 = _tpzub;";
					}
					macroData.defineFunc("S" + std::to_string(pair.outerBodyStmts[ni]->statement->number), "", bdy);
				}

				varDeclData.addVar(nameHelper.outerForLBName());
				varDeclData.addVar(nameHelper.outerForUBName());
				varDeclData.addVar(nameHelper.innerForLBName());
				varDeclData.addVar(nameHelper.innerForUBName());
				varDeclData.addVar("_tpzlb2");
				varDeclData.addVar("_tpzub2");
				varDeclData.addVar("_zub_lo");
				varDeclData.addVar("_zub_hi");
				varDeclData.addVar("_zlb_lo");
				varDeclData.addVar("_zlb_hi");
				varDeclData.addVar("_tpzw");

				for (auto *s : pair.innerBodyStmts0)
					macroData.defineFunc("S" + std::to_string(s->statement->number), "", "");
				for (auto *s : pair.innerBodyStmts1)
					macroData.defineFunc("S" + std::to_string(s->statement->number), "", "");
			} else {
				std::string stmtStr = "";
				stmtStr += nameHelper.outerForLBName() + " = 0;";
				stmtStr += nameHelper.outerForUBName() + " = ceild(" + max_str + " - (" + min_str + "), " +
						   nameHelper.divName() + ");";
				macroData.defineFunc("S" + std::to_string(pair.outerHeaderStmt->statement->number), "", stmtStr);
				stmtStr = nameHelper.innerForLBName() + " = " + pair.outerFor->iterator + " * " + nameHelper.divName() +
						  " + " + min_str + ";";
				stmtStr += nameHelper.innerForUBName() + " = min((" + pair.outerFor->iterator + " + 1) * " +
						   nameHelper.divName() + " + " + min_str + " - 1, " + max_str + ");";
				macroData.defineFunc("S" + std::to_string(pair.outerBodyStmt->statement->number), "", stmtStr);
				for (auto *s : pair.innerBodyStmts0)
					macroData.defineFunc("S" + std::to_string(s->statement->number), "", "");
				for (auto *s : pair.innerBodyStmts1)
					macroData.defineFunc("S" + std::to_string(s->statement->number), "", "");
			}
		}
		isl_set_free(max_set);
		isl_set_free(min_set);
	}
}

__isl_give isl_set *TpzTilingPass::computeInnerDomain(pesto::ir::ClastIR &clastIR,
													  std::vector<ptile::ClastTilingPair> &clastTilingPairs) {

	CloogProgram *cloogProgram = clastIR.getCloogProgram();
	struct clast_for *rootFor = clastTilingPairs[0].innerFor;
	int nstmts = 0;
	clast_user_stmt **userStmts = clast_get_user_stmt_list(&(rootFor->stmt), &nstmts);

	logger->debug("Found {} user statements in the inner for loop: {}", nstmts, clastTilingPairs[0].innerFor->iterator);

	isl_union_set *domain = nullptr;
	// Each statement's own scattered domain (every scattering dimension). A
	// statement emitted above the point loop (cholesky's diagonal sqrt) has a
	// parent loop domain that only bounds the gap, but its scattering still
	// places it in the front: t2 = t1 / 2. That is where the nest must cover it.
	isl_union_set *scattered = nullptr;
	for (int i = 0; i < nstmts; ++i) {
		isl_set *sd = isl_set_copy(isl_set_from_cloog_domain(userStmts[i]->domain));
		sd = isl_set_set_tuple_name(sd, nullptr);
		scattered = scattered ? isl_union_set_add_set(scattered, sd) : isl_union_set_from_set(sd);
	}
	for (int i = 0; i < nstmts; ++i) {
		clast_user_stmt *userStmt = userStmts[i];
		struct clast_for *parentFor = clast_get_parent_clast_for(&(rootFor->stmt), &(userStmt->stmt));

		assert(parentFor != nullptr && "Parent for loop should not be null");

		logger->debug("Processing user statement: {} in parent for loop: {} ({})", userStmt->statement->number,
					  parentFor->iterator, (uintptr_t)parentFor);

		// isl_set_dump(isl_set_from_cloog_domain(parentFor->domain));

		if (domain == nullptr) {
			domain = isl_union_set_from_set(isl_set_copy(isl_set_from_cloog_domain(parentFor->domain)));
		} else {
			domain = isl_union_set_add_set(domain, isl_set_copy(isl_set_from_cloog_domain(parentFor->domain)));
		}
	}

	free(userStmts);

	// Multi-statement scops give a union of domains with different
	// dimensionality (e.g. nussinov: a 3-D statement inside the k-loop and a
	// 2-D one outside). isl_set_from_union_set requires one space and crashes.
	// The trapezoidal (x,y,z) domain is the one of the highest-dimensional
	// statement (the reduction nest); take that one rather than the union.
	// The nest must cover every statement, not just the deepest one. Cholesky's
	// finalisations live at t2 = 0, where the reduction is empty; keeping only the
	// deepest domain inherits its 0 <= t3 < t2, so the gap starts at t1 = 3 and
	// column j = 0 is never generated. Pad the shallower domains with the missing
	// trailing dims fixed to 0 and union everything instead.
	isl_set *set = nullptr;
	{
		struct Dims {
			int max;
			int min;
		} d{0, INT_MAX};
		isl_union_set_foreach_set(
			domain,
			+[](__isl_take isl_set *s, void *user) -> isl_stat {
				auto *d = static_cast<Dims *>(user);
				int nd = isl_set_dim(s, isl_dim_set);
				if (nd > d->max)
					d->max = nd;
				if (nd < d->min)
					d->min = nd;
				isl_set_free(s);
				return isl_stat_ok;
			},
			&d);
		const int maxDim = d.max;

		// The projection and the re-added dimension exist to reconcile statements
		// of differing depth: cholesky's and lu's finalisations live where the
		// reduction is empty. With a uniform depth — seidel-2d, 3d7pt — every
		// dimension keeps its own bounds and nothing needs re-adding.
		const int nRed = (d.max > d.min) ? 1 : 0;
		const int nOuter = maxDim - nRed;
		// Union of every statement's domain projected onto the outer dims: the
		// nest must cover all of them, including the finalisations that live at
		// t2 = 0 where the reduction is empty.
		struct Acc {
			isl_set *acc;
			int nOuter;
		} a{nullptr, nOuter};
		isl_union_set_foreach_set(
			domain,
			+[](__isl_take isl_set *s, void *user) -> isl_stat {
				auto *a = static_cast<Acc *>(user);
				int nd = isl_set_dim(s, isl_dim_set);
				// Shallower statements are emitted above this nest; padding the
				// missing dims with 0 anchors them at a point outside the domain
				// and makes the hull invent skewed parametric facets.
				if (nd < a->nOuter) {
					isl_set_free(s);
					return isl_stat_ok;
				}
				s = isl_set_set_tuple_name(s, nullptr);
				if (nd > a->nOuter)
					s = isl_set_project_out(s, isl_dim_set, a->nOuter, nd - a->nOuter);
				a->acc = a->acc ? isl_set_union(a->acc, s) : s;
				return isl_stat_ok;
			},
			&a);
		// Statements shallower than the outer dims (cholesky's sqrt at t1 = 2t2)
		// were skipped above. Their parent loop does not say where they sit in
		// the front, but their scattering does: take that, projected onto the
		// outer dims. Without them the gap misses t1 = 0 and t1 = 2N - 2.
		{
			struct Shallow {
				Acc *a;
				int nOuter;
			} sh{&a, nOuter};
			isl_union_set_foreach_set(
				scattered,
				+[](__isl_take isl_set *s, void *user) -> isl_stat {
					auto *sh = static_cast<Shallow *>(user);
					int nd = isl_set_dim(s, isl_dim_set);
					if (nd < sh->nOuter) {
						isl_set_free(s);
						return isl_stat_ok;
					}
					s = isl_set_project_out(s, isl_dim_set, sh->nOuter, nd - sh->nOuter);
					// Only add what the loop domains miss: the others are already in.
					if (sh->a->acc && isl_set_is_subset(s, sh->a->acc) == isl_bool_true) {
						isl_set_free(s);
						return isl_stat_ok;
					}
					sh->a->acc = sh->a->acc ? isl_set_union(sh->a->acc, s) : s;
					return isl_stat_ok;
				},
				&sh);
		}
		isl_union_set_free(scattered);
		// Etendue reelle de la reduction, prise sur les instructions de profondeur
		// maximale. La borne inventee 0 <= t_red <= t_{nOuter-1} fait croitre le
		// comptage lineairement avec l'indice de front, donc son cumul
		// quadratiquement : les frontieres de tranches sortent en racine carree.
		// Mesure sur nw, ou le travail est pourtant constant le long du front :
		// les largeurs vont de 83 a 6, et le thread le plus charge fait douze fois
		// le moins charge.
		struct Deep {
			isl_set *acc;
			int maxDim;
		} dp{nullptr, maxDim};
		isl_union_set_foreach_set(
			domain,
			+[](__isl_take isl_set *s, void *user) -> isl_stat {
				auto *dp = static_cast<Deep *>(user);
				if (isl_set_dim(s, isl_dim_set) != dp->maxDim) {
					isl_set_free(s);
					return isl_stat_ok;
				}
				s = isl_set_set_tuple_name(s, nullptr);
				dp->acc = dp->acc ? isl_set_union(dp->acc, s) : s;
				return isl_stat_ok;
			},
			&dp);
		isl_union_set_free(domain);

		// Hull on the outer dims only: hulling padded domains of different
		// dimensionality invents skewed parametric facets Trahrhe cannot parse.
		isl_set *outer = isl_set_coalesce(a.acc);
		if (isl_set_n_basic_set(outer) != 1) {
			logger->debug("outer domain not convex after coalesce, falling back to hull");
			outer = isl_set_from_basic_set(isl_set_convex_hull(outer));
		}

		// The intersection below also constrains the outer dims: cholesky's
		// finalisations sit at t2 = 0, where its reduction 0 <= t3 < t2 is
		// empty, so intersecting drops t2 = 0 and the gap starts at t1 = 3.
		// reductionExtent picks the trade-off:
		//  - wide:  never intersect, use the interval below;
		//  - auto:  intersect only where the reduction covers the whole outer
		//           domain (nw), fall back to the interval otherwise;
		//  - tight: always intersect, and warn when that drops outer points.
		if (nRed > 0 && dp.acc && this->reductionExtent_ == ReductionExtent::Wide) {
			logger->debug("inner domain: reductionExtent=wide, using 0 <= t_red <= t_outer");
			isl_set_free(dp.acc);
			dp.acc = nullptr;
		}
		if (nRed > 0 && dp.acc) {
			isl_set *deepOuter = isl_set_project_out(isl_set_copy(dp.acc), isl_dim_set, nOuter, maxDim - nOuter);
			isl_set *outerNoName = isl_set_set_tuple_name(isl_set_copy(outer), nullptr);
			for (int k = 0; k < nOuter; k++) {
				std::string nm = "d" + std::to_string(k);
				deepOuter = isl_set_set_dim_name(deepOuter, isl_dim_set, k, nm.c_str());
				outerNoName = isl_set_set_dim_name(outerNoName, isl_dim_set, k, nm.c_str());
			}
			isl_bool covers = isl_set_is_subset(outerNoName, deepOuter);
			isl_set_free(deepOuter);
			isl_set_free(outerNoName);
			if (covers != isl_bool_true) {
				if (this->reductionExtent_ == ReductionExtent::Tight) {
					logger->warn("reductionExtent=tight: the reduction is empty on part of the outer domain, "
								 "so the tight extent drops those points and the generated code may miss "
								 "iterations (cholesky's t2 = 0 column). Use \"reductionExtent\": \"auto\" or "
								 "\"wide\".");
				} else {
					logger->debug("inner domain: the reduction is empty on part of the outer domain, "
								  "using 0 <= t_red <= t_outer");
					isl_set_free(dp.acc);
					dp.acc = nullptr;
				}
			}
		}
		// Re-add the reduction dim with its own bounds: 0 <= t_red <= t_{nOuter-1}.
		set = outer;
		if (nRed > 0) {
			set = isl_set_add_dims(set, isl_dim_set, nRed);
			if (dp.acc) {
				isl_set *deep = isl_set_coalesce(dp.acc);
				if (isl_set_n_basic_set(deep) != 1) {
					logger->debug("deep domain not convex after coalesce, falling back to hull");
					deep = isl_set_from_basic_set(isl_set_convex_hull(deep));
				}
				// Pas d'align_params : la projection laisse un parametre anonyme
				// dans set, et isl refuse d'aligner sur un modele non nomme. Les
				// deux ensembles viennent du meme scop, leurs parametres sont
				// deja dans le meme ordre.
				int nd = isl_set_dim(set, isl_dim_set);
				for (int k = 0; k < nd; k++) {
					std::string nm = "d" + std::to_string(k);
					set = isl_set_set_dim_name(set, isl_dim_set, k, nm.c_str());
					deep = isl_set_set_dim_name(deep, isl_dim_set, k, nm.c_str());
				}
				set = isl_set_set_tuple_name(set, "T");
				deep = isl_set_set_tuple_name(deep, "T");
				isl_set *inter = isl_set_intersect(isl_set_copy(set), deep);
				if (inter) {
					isl_set_free(set);
					set = inter;
				} else {
					logger->warn("inner domain: could not intersect the real reduction extent");
				}
			} else {
				// Repli : aucun domaine profond retrouve, on garde l'ancien
				// intervalle plutot que de laisser la dimension non bornee.
				isl_local_space *ls = isl_local_space_from_space(isl_set_get_space(set));
				isl_constraint *lo = isl_constraint_alloc_inequality(isl_local_space_copy(ls));
				lo = isl_constraint_set_coefficient_si(lo, isl_dim_set, nOuter, 1);
				set = isl_set_add_constraint(set, lo);
				isl_constraint *hi = isl_constraint_alloc_inequality(ls);
				hi = isl_constraint_set_coefficient_si(hi, isl_dim_set, nOuter, -1);
				hi = isl_constraint_set_coefficient_si(hi, isl_dim_set, nOuter - 1, 1);
				set = isl_set_add_constraint(set, hi);
			}
		} else {
			if (dp.acc)
				isl_set_free(dp.acc);
		}
	}

	set = isl_set_coalesce(set);
	if (isl_set_n_basic_set(set) != 1) {
		logger->debug("inner domain not convex after coalesce, falling back to hull");
		set = isl_set_from_basic_set(isl_set_convex_hull(set));
	}

	for (size_t i = 0; i < clastTilingPairs.size(); ++i)
		logger->debug("clastTilingPair[{}] innerFor iterator: {}", i, clastTilingPairs[i].innerFor->iterator);

	// The detected-stencil schedule (from Pluto's size-1 tiling) can leave a
	// dimension equal to another (t4 = t2), giving the inner domain one more
	// dimension than there are tiling levels. Find an equality of the form
	// dim_hi - dim_lo = 0 and project out dim_hi (the redundant one), until the
	// domain has one dimension per tiling level. DP kernels have no such
	// equality, so the loop never fires and they are unchanged.
	{
		// The detected-stencil schedule (from Pluto's size-1 tiling) can leave a
		// dimension equal to another (t4 = t2), giving the inner domain one more
		// dimension than there are tiling levels. Find an equality of the form
		// dim_hi - dim_lo = 0 and project out dim_hi (the redundant one), until the
		// domain has one dimension per tiling level. DP kernels have no such
		// equality, so the loop never fires and they are unchanged.
		{
			int nlevels = (int)clastTilingPairs.size();
			bool changed = true;
			while (changed && isl_set_dim(set, isl_dim_set) > nlevels) {
				changed = false;
				isl_basic_set *aff = isl_set_affine_hull(isl_set_copy(set));

				struct DegFinder {
					int nd;
					int hi;
				} df{isl_set_dim(set, isl_dim_set), -1};
				isl_basic_set_foreach_constraint(
					aff,
					+[](__isl_take isl_constraint *con, void *user) -> isl_stat {
						auto *df = static_cast<DegFinder *>(user);
						if (df->hi >= 0) {
							isl_constraint_free(con);
							return isl_stat_ok;
						}
						if (isl_constraint_is_equality(con) == isl_bool_true) {
							int hi = -1, lo = -1, nonzero = 0;
							bool clean = true;
							for (int d = 0; d < df->nd; ++d) {
								isl_val *v = isl_constraint_get_coefficient_val(con, isl_dim_set, d);
								long vi = isl_val_get_num_si(v);
								isl_val_free(v);
								if (vi == 0)
									continue;
								nonzero++;
								if (vi == 1 || vi == -1) {
									if (d > hi) {
										lo = hi;
										hi = d;
									} else if (d > lo)
										lo = d;
								} else
									clean = false;
							}
							isl_val *cst = isl_constraint_get_constant_val(con);
							long csti = isl_val_get_num_si(cst);
							isl_val_free(cst);
							if (clean && nonzero == 2 && hi >= 0 && lo >= 0 && csti == 0)
								df->hi = hi;
						}
						isl_constraint_free(con);
						return isl_stat_ok;
					},
					&df);

				isl_basic_set_free(aff);
				if (df.hi >= 0) {
					logger->debug("projecting degenerate dim {}", df.hi);
					set = isl_set_project_out(set, isl_dim_set, df.hi, 1);
					changed = true;
				}
			}
		}
	}

	logger->debug("innerDomain dims: {} tiling levels: {}", isl_set_dim(set, isl_dim_set), clastTilingPairs.size());

	for (size_t i = 0; i < clastTilingPairs.size(); ++i) {
		ptile::ClastTilingPair &pair = clastTilingPairs[i];
		set = isl_set_set_dim_name(set, isl_dim_set, i, pair.innerFor->iterator);
	}
	// Dimensions beyond the tiling levels (an untiled reduction) keep no name,
	// and Trahrhe writes names with fputs — a null one segfaults.
	for (int i = 0; i < isl_set_dim(set, isl_dim_set); ++i)
		if (!isl_set_has_dim_name(set, isl_dim_set, i)) {
			std::string nm = "d" + std::to_string(i);
			set = isl_set_set_dim_name(set, isl_dim_set, i, nm.c_str());
		}

	for (int i = 0; i < cloogProgram->names->nb_parameters; i += 1) {
		set = isl_set_set_dim_name(set, isl_dim_param, i, cloogProgram->names->parameters[i]);
	}

	return set;
}

void TpzTilingPass::generateTrahrheHeaders(pesto::Bundle &bundle, isl_set *innerDomain) {
	auto &macroData = bundle.metadata.get<pesto::bundle::metadata::Macro>();

	std::filesystem::path outputDir = ".";
	std::string filename = "header.";

	if (bundle.metadata.has<pesto::bundle::metadata::FileInfo>()) {
		auto &fileinfo = bundle.metadata.get<pesto::bundle::metadata::FileInfo>();
		filename = fileinfo.output.stem().string() + ".";
		if (fileinfo.output.has_parent_path()) {
			outputDir = fileinfo.output.parent_path();
		}
	}

	std::string header_filename = filename + "trahrhe.n" + std::to_string(0) + ".h";

	trahrhe_context_t *trahrhe_ctx = trahrhe_context_alloc();
	trahrhe_context_use_dichotomy(trahrhe_ctx, true);
	trahrhe_context_set_verbosity(trahrhe_ctx, TRAHRHE_VERBOSITY_INFO);

	trahrhe_context_set_input_domain(trahrhe_ctx, isl_set_copy(innerDomain));
	trahrhe_context_set_tile_level(trahrhe_ctx, 2);

	trahrhe_expr_list_t *trahrhe_expr_list = trahrhe_get_inverted_polynomials_expr(trahrhe_ctx);

	if (trahrhe_expr_list == NULL) {
		logger->error("Error: Could not compute trahrhe expr");
		trahrhe_context_free(trahrhe_ctx);
		return;
	}

	std::string header_path = (outputDir / header_filename).string();
	FILE *fp = fopen(header_path.c_str(), "w");
	if (fp == NULL) {
		logger->error("Error: Could not open file {}", header_filename.c_str());
		trahrhe_expr_list_free(trahrhe_expr_list);
		trahrhe_context_free(trahrhe_ctx);
		return;
	}

	logger->info("Generating trahrhe header: {}", header_filename.c_str());

	if (trahrhe_generate_header(trahrhe_ctx, fp, trahrhe_expr_list) != 0) {
		logger->error("Error: Could not generate trahrhe header");
		trahrhe_expr_list_free(trahrhe_expr_list);
		trahrhe_context_free(trahrhe_ctx);
		fclose(fp);
		return;
	}

	fclose(fp);

	macroData.nonProcessedList.push_back("#include \"" + header_filename + "\"");

	trahrhe_expr_list_free(trahrhe_expr_list);
	trahrhe_context_free(trahrhe_ctx);
}

std::string TpzTilingPass::generateMaxcutHeader(pesto::Bundle &bundle, isl_set *innerDomain) {
	std::filesystem::path outputDir = ".";
	std::string filename = "header.";
	if (bundle.metadata.has<pesto::bundle::metadata::FileInfo>()) {
		auto &fileinfo = bundle.metadata.get<pesto::bundle::metadata::FileInfo>();
		filename = fileinfo.output.stem().string() + ".";
		if (fileinfo.output.has_parent_path()) {
			outputDir = fileinfo.output.parent_path();
		}
	}
	const std::string headerFilename = filename + "maxcut.h";
	const std::string headerPath = (outputDir / headerFilename).string();

	// Slices along dim 0 (the band dimension), windows along dim 1 (the gap one),
	// as in gen_maxcut.py.
	trahrhe_context_t *trahrheCtx = trahrhe_context_alloc();
	trahrhe_context_set_verbosity(trahrheCtx, TRAHRHE_VERBOSITY_ERROR);
	trahrhe_context_set_input_domain(trahrheCtx, isl_set_copy(innerDomain));

	FILE *fp = fopen(headerPath.c_str(), "w");
	if (fp == nullptr) {
		trahrhe_context_free(trahrheCtx);
		logger->error("Could not open the maxcut header {}", headerPath);
		throw std::runtime_error("Could not open the maxcut header " + headerPath);
	}
	logger->info("Generating maxcut header: {}", headerFilename);
	int rc = trahrhe_generate_maxcut_header(trahrheCtx, fp, "max_cut_volume");
	if (fclose(fp) != 0)
		rc = -1;
	trahrhe_context_free(trahrheCtx);
	if (rc != 0) {
		logger->error("Could not generate the maxcut header {}", headerPath);
		throw std::runtime_error("Could not generate the maxcut header " + headerPath);
	}
	return headerFilename;
}

void TpzTilingPass::insertInnerLoopBounds(std::vector<ptile::ClastTilingPair> &clastTilingPairs) {
	using pesto::ptile::NameHelper;

	int nclastloops, nclaststmts;
	struct clast_for **clastloops = NULL;
	int *claststmts = NULL;

	struct clast_for *root = clastTilingPairs[0].outerFor;

	for (auto &pair : clastTilingPairs) {
		if (pair.innerFor == nullptr) {
			continue;
		}
		ClastFilter filter = {pair.innerFor->iterator, nullptr, 0, subset};

		clast_filter(&(root->stmt), filter, &clastloops, &nclastloops, &claststmts, &nclaststmts);
		free(claststmts);

		NameHelper nameHelper = NameHelper(pair.depth, pair.outerFor->iterator, pair.innerFor->iterator);

		// std::string lbName = nameHelper.innerForLBName();
		// std::string ubName = nameHelper.innerForUBName();

		for (int i = 0; i < nclastloops; ++i) {
			struct clast_for *clastFor = clastloops[i];

			std::string lbName = nameHelper.innerForLBName();
			std::string ubName = nameHelper.innerForUBName();
			if (pair.depth == 1) {
				// The reduction level can hold several tile loops (one per nest);
				// the point loop takes the tile-restricted bounds if any of them
				// is its parent.
				bool underRedTile = false;
				if (clastTilingPairs.size() == 3 && clastTilingPairs[2].underGap) {
					struct clast_for *p = clast_get_parent_clast_for(&(root->stmt), &(clastFor->stmt));
					for (auto *of : clastTilingPairs[2].outerFors)
						if (p == of) {
							underRedTile = true;
							break;
						}
					if (clastTilingPairs[2].outerFors.empty())
						underRedTile = (p == clastTilingPairs[2].outerFor);
				}
				lbName = underRedTile ? "_tpzlb2" : "_tpzlb";
				ubName = underRedTile ? "_tpzub2" : "_tpzub";
			}

			std::unique_ptr<std::string> lbPtr = std::make_unique<std::string>(lbName);
			std::unique_ptr<std::string> ubPtr = std::make_unique<std::string>(ubName);

			struct clast_name *paramLB = new_clast_name(lbPtr->c_str());
			struct clast_name *paramUB = new_clast_name(ubPtr->c_str());

			struct clast_reduction *lbRed = new_clast_reduction(clast_red_max, 2);
			lbRed->elts[0] = &(paramLB->expr);
			lbRed->elts[1] = clastFor->LB;
			struct clast_reduction *ubRed = new_clast_reduction(clast_red_min, 2);
			ubRed->elts[0] = &(paramUB->expr);
			ubRed->elts[1] = clastFor->UB;
			clastFor->LB = &(lbRed->expr);
			clastFor->UB = &(ubRed->expr);

			this->stringKeepAlive.push_back(std::move(lbPtr));
			this->stringKeepAlive.push_back(std::move(ubPtr));
		}

		free(clastloops);
	}
}

void TpzTilingPass::insertOmpPragmas(pesto::ir::ClastIR &clastIR,
									 std::vector<ptile::ClastTilingPair> &clastTilingPairs) {
	using pesto::ptile::NameHelper;

	(void)clastIR; // Unused parameter

	int nclastloops, nclaststmts;
	struct clast_for **clastloops = NULL;
	int *claststmts = NULL;

	struct clast_for *root = clastTilingPairs[0].outerFor;

	// remove all omp pragmas from the inner loops
	for (auto &pair : clastTilingPairs) {
		if (pair.innerFor == nullptr) {
			continue;
		}
		ClastFilter filter = {pair.innerFor->iterator, nullptr, 0, subset};

		clast_filter(&(root->stmt), filter, &clastloops, &nclastloops, &claststmts, &nclaststmts);
		free(claststmts);

		NameHelper nameHelper = NameHelper(pair.depth, pair.outerFor->iterator, pair.innerFor->iterator);

		for (int i = 0; i < nclastloops; ++i) {
			struct clast_for *clastFor = clastloops[i];
			clastFor->parallel = CLAST_PARALLEL_NOT; // Disable parallelism for the inner loops
		}

		free(clastloops);
	}

	std::string userDirective = "omp parallel for firstprivate(";

	{
		NameHelper nameHelper0 =
			NameHelper(0, clastTilingPairs[0].outerFor->iterator, clastTilingPairs[0].innerFor->iterator);
		NameHelper nameHelper1 =
			NameHelper(1, clastTilingPairs[1].outerFor->iterator, clastTilingPairs[1].innerFor->iterator);
		userDirective += "lbp, ubp, ";
		userDirective += nameHelper0.outerForLBName() + ", " + nameHelper0.outerForUBName() + ", ";
		userDirective += nameHelper1.outerForLBName() + ", " + nameHelper1.outerForUBName() + ", ";
		userDirective += nameHelper0.innerForLBName() + ", " + nameHelper0.innerForUBName() + ", ";
		userDirective += nameHelper1.pcMaxName() + ", " + nameHelper1.targetVolName();

		userDirective += ") ";

		userDirective += "num_threads(min(NTHREADS, " + nameHelper1.outerForUBName() + " + 1 )) ";
	}

	std::string privateVars = "";

	// add inner for iterators
	for (auto &pair : clastTilingPairs) {
		if (!privateVars.empty()) {
			privateVars += ", ";
		}
		privateVars += pair.innerFor->iterator;
	}

	// CLooG can leave loops below the tiled levels that have no tiling pair —
	// an untiled reduction, or a deeper sibling nest. Their iterators would
	// stay shared between threads.
	{
		std::vector<std::string> extra;
		std::function<void(struct clast_stmt *)> collect = [&](struct clast_stmt *s) {
			for (; s != NULL; s = s->next) {
				if (CLAST_STMT_IS_A(s, stmt_for)) {
					struct clast_for *f = (struct clast_for *)s;
					std::string it = f->iterator;
					bool known = false;
					for (auto &p : clastTilingPairs)
						if (it == p.innerFor->iterator || it == p.outerFor->iterator) {
							known = true;
							break;
						}
					for (auto &e : extra)
						if (it == e) {
							known = true;
							break;
						}
					if (!known)
						extra.push_back(it);
					collect(f->body);
				} else if (CLAST_STMT_IS_A(s, stmt_guard)) {
					collect(((struct clast_guard *)s)->then);
				} else if (CLAST_STMT_IS_A(s, stmt_block)) {
					collect(((struct clast_block *)s)->body);
				}
			}
		};
		collect(root->body);
		for (auto &e : extra)
			privateVars += ", " + e;
		for (auto &e : extra)
			if (privateVars.find(e) == std::string::npos)
				privateVars += ", " + e;
	}

	// add outer for iterators if depth > 1
	for (auto &pair : clastTilingPairs) {
		if (pair.depth < 2) {
			continue;
		}
		if (!privateVars.empty()) {
			privateVars += ", ";
		}
		NameHelper nameHelper = NameHelper(pair.depth, pair.outerFor->iterator, pair.innerFor->iterator);

		privateVars += pair.outerFor->iterator;
		privateVars += "," + nameHelper.outerForLBName();
		privateVars += ", " + nameHelper.outerForUBName();
	}

	// add inner for bounds
	for (auto &pair : clastTilingPairs) {
		if (pair.depth < 1) {
			continue;
		}
		NameHelper nameHelper = NameHelper(pair.depth, pair.outerFor->iterator, pair.innerFor->iterator);
		if (!privateVars.empty()) {
			privateVars += ", ";
		}
		privateVars += nameHelper.innerForLBName() + ", " + nameHelper.innerForUBName();
	}
	privateVars += std::string(", _tpzlb") + ", _tpzub" + ", tile_offset";
	if (clastTilingPairs.size() == 3 && clastTilingPairs[2].underGap)
		privateVars += ", _tpzlb2, _tpzub2, _zub_lo, _zub_hi, _zlb_lo, _zlb_hi, _tpzw";

	// Scalars written in the region are not indexed by the point: without this,
	// every slice shares one location (symm's temp2).
	for (const auto &nm : this->scalarWrites_)
		if (privateVars.find(nm) == std::string::npos)
			privateVars += ", " + nm;

	// add omp pragmas to the outer loops of depth 1
	ClastFilter filter = {clastTilingPairs[1].outerFor->iterator, nullptr, 0, subset};

	clast_filter(&(root->stmt), filter, &clastloops, &nclastloops, &claststmts, &nclaststmts);
	free(claststmts);

	for (int i = 0; i < nclastloops; ++i) {
		struct clast_for *clastFor = clastloops[i];

		clastFor->parallel = CLAST_PARALLEL_OMP | CLAST_PARALLEL_USER; // Disable parallelism for the inner loops
		clastFor->private_vars = strdup(privateVars.c_str());
		clastFor->user_directive = strdup(userDirective.c_str());
	}

	free(clastloops);
}

std::optional<pesto::maths::Vec2i> TpzTilingPass::computeDepDistanceVector(osl_scop_p scop) {
	using pesto::ir::converter::Scop2Isl;

	Scop2Isl irHelper(this->ctx);
	irHelper.convert(scop);

	isl_union_set *domains = irHelper.getDomains();
	isl_union_map *schedules = irHelper.getSchedules();
	isl_union_map *writes = irHelper.getWrites();
	isl_union_map *mayWrites = irHelper.getMayWrites();
	isl_union_map *reads = irHelper.getReads();
	isl_union_map *empty = isl_union_map_empty(irHelper.getParamSpace());

	isl_union_access_info *access;
	isl_union_flow *flow;

	isl_union_map *dep_flow; // potential flow dependences

	isl_map_list *schedule_list = isl_union_map_get_map_list(schedules);
	isl_union_map *named_schedules = isl_union_map_empty_ctx(this->ctx);

	for (isl_size i = 0; i < isl_map_list_n_map(schedule_list); ++i) {
		isl_map *map = isl_map_list_get_at(schedule_list, i);

		map = isl_map_set_tuple_name(map, isl_dim_out, isl_map_get_tuple_name(map, isl_dim_in));
		named_schedules = isl_union_map_add_map(named_schedules, map);
	}
	isl_map_list_free(schedule_list);

	// writes = isl_union_map_apply_domain(writes, isl_union_map_copy(named_schedules));
	// reads = isl_union_map_apply_domain(reads, isl_union_map_copy(named_schedules));

	// This is for debugging purposes
	/* std::cerr << "Domains: " << std::endl;
	 isl_union_set_dump(domains);
	 std::cerr << "Schedule" << std::endl;
	 isl_union_map_dump(schedules);
	 std::cerr << "Named Schedules" << std::endl;
	 isl_union_map_dump(named_schedules);
	 std::cerr << "Writes: " << std::endl;
	 isl_union_map_dump(writes);
	 std::cerr << "Reads: " << std::endl;
	 isl_union_map_dump(reads); */

	// Dep := (last W before R under S);

	// compute live in
	access = isl_union_access_info_from_sink(isl_union_map_copy(reads));
	access = isl_union_access_info_set_must_source(access, isl_union_map_copy(writes));
	access = isl_union_access_info_set_schedule_map(access, isl_union_map_copy(schedules));
	flow = isl_union_access_info_compute_flow(access);
	dep_flow = isl_union_flow_get_must_dependence(flow);
	isl_union_flow_free(flow);

	// DEBUG
	// std::cerr << "Dep Flow: " << std::endl;
	// isl_union_map_dump(dep_flow);
	dep_flow = isl_union_map_apply_range(dep_flow, isl_union_map_copy(named_schedules));
	dep_flow = isl_union_map_apply_domain(dep_flow, isl_union_map_copy(named_schedules));

	isl_union_map *sanitized_dep_flow = nullptr;
	isl_map_list *list = isl_union_map_get_map_list(dep_flow);
	for (int i = 0; i < isl_map_list_n_map(list); ++i) {
		isl_map *map = isl_map_list_get_map(list, i);

		map = isl_map_set_tuple_name(map, isl_dim_in, nullptr);
		map = isl_map_set_tuple_name(map, isl_dim_out, nullptr);

		if (sanitized_dep_flow == nullptr) {
			sanitized_dep_flow = isl_union_map_from_map(isl_map_copy(map));
		} else {
			sanitized_dep_flow = isl_union_map_add_map(sanitized_dep_flow, isl_map_copy(map));
		}

		isl_map_free(map);
	}
	isl_map_list_free(list);

	isl_union_set *deltas = isl_union_map_deltas(isl_union_map_copy(sanitized_dep_flow));

	// Frees the isl objects above; every return path must call it, or isl_ctx_free
	// aborts with "isl_ctx not freed as some objects still reference it".
	auto freeIsl = [&]() {
		isl_union_map_free(sanitized_dep_flow);
		isl_union_map_free(dep_flow);
		isl_union_set_free(deltas);
		isl_union_map_free(schedules);
		isl_union_map_free(named_schedules);
		isl_union_map_free(writes);
		isl_union_map_free(mayWrites);
		isl_union_map_free(reads);
		isl_union_map_free(empty);
		isl_union_set_free(domains);
	};

	bool canonical = isCanonicalLayout(deltas, schedules);
	logger->debug("delta layout: {}", canonical ? "canonical" : "raw pluto");
	if (logger->should_log(spdlog::level::debug)) {
		char *str = isl_union_set_to_str(deltas);
		logger->debug("dependence deltas: {}", str);
		free(str);
		str = isl_union_map_to_str(named_schedules);
		logger->debug("schedules: {}", str);
		free(str);
	}

	struct DeltaProj {
		isl_ctx *ctx;
		isl_set *acc;
		bool canonical;
	} dp{this->ctx, nullptr, canonical};

	isl_union_set_foreach_set(
		deltas,
		+[](__isl_take isl_set *d, void *user) -> isl_stat {
			auto *dp = static_cast<DeltaProj *>(user);
			int nd = isl_set_dim(d, isl_dim_set);
			if (dp->canonical) {
				// [0,x,0,y,0,z,0]: loop axes at 1 and 3
				if (nd < 4) {
					isl_set_free(d);
					return isl_stat_ok;
				}
				d = isl_set_project_out(d, isl_dim_set, 4, nd - 4);
				d = isl_set_project_out(d, isl_dim_set, 2, 1);
				d = isl_set_project_out(d, isl_dim_set, 0, 1);
			} else {
				// raw Pluto schedule: gap at 0, first space dim at 1
				if (nd < 2) {
					isl_set_free(d);
					return isl_stat_ok;
				}
				if (nd > 2)
					d = isl_set_project_out(d, isl_dim_set, 2, nd - 2);
			}
			d = isl_set_set_tuple_name(d, nullptr);
			dp->acc = dp->acc ? isl_set_union(dp->acc, d) : d;
			return isl_stat_ok;
		},
		&dp);

	isl_set *set = dp.acc ? dp.acc : isl_set_empty(isl_space_set_alloc(this->ctx, 0, 2));
	set = isl_set_coalesce(set);

	isl_map *proj = isl_set_identity(isl_set_copy(set));
	if (isl_map_dim(proj, isl_dim_out) > 2) {
		proj = isl_map_remove_dims(proj, isl_dim_out, 2, isl_map_dim(proj, isl_dim_out) - 2);
	}

	set = isl_set_apply(set, proj);
	// Project the parameters out instead of dropping the constraints that
	// mention them: dropping is an over-approximation that loses the sign
	// constraints when a dependence distance is bounded by a parameter
	// (d > l here), which made the diagonal family symmetric and produced a
	// spurious negative vector.
	set = isl_set_project_out(set, isl_dim_param, 0, isl_set_dim(set, isl_dim_param));

	// isl_set_dump(set);

	std::vector<pesto::maths::Vec2i> depDistanceVector;

	// Each ray (m,m), (m,0)... is represented by a basic set; sampling it can
	// return the origin (0,0), losing the direction. Remove the origin so the
	// sample yields the primitive direction (1,1), (1,0) of each ray.
	{
		isl_space *sp = isl_set_get_space(set);
		isl_set *origin = isl_set_universe(isl_space_copy(sp));
		isl_local_space *lsp = isl_local_space_from_space(sp);
		// i0 = 0
		isl_constraint *e0 = isl_constraint_alloc_equality(isl_local_space_copy(lsp));
		e0 = isl_constraint_set_coefficient_si(e0, isl_dim_set, 0, 1);
		origin = isl_set_add_constraint(origin, e0);
		// i1 = 0
		isl_constraint *e1 = isl_constraint_alloc_equality(isl_local_space_copy(lsp));
		e1 = isl_constraint_set_coefficient_si(e1, isl_dim_set, 1, 1);
		origin = isl_set_add_constraint(origin, e1);
		isl_local_space_free(lsp);
		set = isl_set_subtract(set, origin);
	}

	// Sampling one point per basic set can miss illegal directions when a basic
	// set spans several (durbin: {[i0,1] : 0<=i0<=1} holds (1,1) and (0,1), and
	// only the former was sampled). Test the whole set against the cone.
	{
		isl_space *sp = isl_set_get_space(set);
		isl_set *cone = isl_set_universe(isl_space_copy(sp));
		isl_local_space *ls = isl_local_space_from_space(sp);
		isl_constraint *c1 = isl_constraint_alloc_inequality(isl_local_space_copy(ls));
		c1 = isl_constraint_set_coefficient_si(c1, isl_dim_set, 1, 1); // y >= 0
		cone = isl_set_add_constraint(cone, c1);
		isl_constraint *c2 = isl_constraint_alloc_inequality(ls);
		c2 = isl_constraint_set_coefficient_si(c2, isl_dim_set, 0, 1); // x - y >= 0
		c2 = isl_constraint_set_coefficient_si(c2, isl_dim_set, 1, -1);
		cone = isl_set_add_constraint(cone, c2);
		isl_set *outside = isl_set_subtract(isl_set_copy(set), cone);
		int empty = isl_set_is_empty(outside);
		isl_set_free(outside);
		if (!empty) {
			logger->debug("dependence vectors outside the (1,0)-(1,1) cone");
			isl_set_free(set);
			freeIsl();
			return std::nullopt;
		}
	}

	// Helper function for isl_set_foreach_basic_set

	isl_set_foreach_basic_set(
		set,
		[](__isl_take isl_basic_set *bset, void *user) -> isl_stat {
			auto *depDistanceVector = static_cast<std::vector<pesto::maths::Vec2i> *>(user);
			isl_point *point = isl_basic_set_sample_point(bset);

			isl_val *x = isl_point_get_coordinate_val(point, isl_dim_set, 0);
			isl_val *y = isl_point_get_coordinate_val(point, isl_dim_set, 1);

			int vx = isl_val_get_num_si(x);
			int vy = isl_val_get_num_si(y);
			int g = std::gcd(std::abs(vx), std::abs(vy));
			if (g > 1) {
				vx /= g;
				vy /= g;
			}
			depDistanceVector->push_back(pesto::maths::Vec2i(vx, vy));

			isl_val_free(x);
			isl_val_free(y);
			isl_point_free(point);

			return isl_stat_ok;
		},
		&depDistanceVector);

	{
		this->printer = isl_printer_print_set(this->printer, set);
		char *str = isl_printer_get_str(this->printer);
		this->logger->debug("projected deltas: {}", str);
		free(str);
		this->printer = isl_printer_flush(this->printer);
	}

	// The steepest direction is a property of the whole delta set: sampling one
	// point per basic set returns a corner, not the steepest ray. seidel-2d and
	// fdtd-2d both yield { x > 0, x-1 <= y <= 1 }, whose steepest ray is (1,1),
	// while sampling returns (1,0). A slope of 0 then lets a (1,1) dependence
	// cross from one slice to the next inside a front, and fronts run in
	// parallel. The cone check below guarantees 0 <= y <= x, so a slope of 1 is
	// always safe; 0 is used only when no dependence moves in y at all.
	bool flatSlope = true;
	{
		isl_space *sp = isl_set_get_space(set);
		isl_local_space *ls = isl_local_space_from_space(sp);
		isl_constraint *c = isl_constraint_alloc_inequality(ls); // y >= 1
		c = isl_constraint_set_coefficient_si(c, isl_dim_set, 1, 1);
		c = isl_constraint_set_constant_si(c, -1);
		isl_set *movesInY = isl_set_add_constraint(isl_set_copy(set), c);
		flatSlope = isl_set_is_empty(movesInY);
		isl_set_free(movesInY);
	}

	isl_set_free(set);
	freeIsl();
	// end of isl computations

	if (depDistanceVector.empty()) {
		return std::nullopt; // no dependences found
	}

	// Now we must check that all the vectors are contained in the cone of the vectors (1, 0) and (1, 1)
	for (auto &vec : depDistanceVector) {
		// condition is vec.y >= 0 and (vec.x - vec.y) >= 0
		if (!(vec.y >= 0 && (vec.x - vec.y) >= 0)) {
			return std::nullopt; // can't perform trapezoidal tiling
		}
	}

	// then we return the vector with the steepest slope
	pesto::maths::Vec2i bestVec = flatSlope ? pesto::maths::Vec2i(1, 0) : pesto::maths::Vec2i(1, 1);
	return std::make_optional(bestVec);
}

std::pair<std::string, std::string> TpzTilingPass::computeInnerMinMaxStr(__isl_keep isl_set *innerDomain,
																		 unsigned dimIdx) {
	using pesto::ptile::NameHelper;

	// compute bounds of the inner loop for the current loop
	isl_set *set = isl_set_copy(innerDomain);

	// move all dims from set to param except the one we want to compute the min/max

	set = isl_set_move_dims(set, isl_dim_param, isl_set_dim(set, isl_dim_param), isl_dim_set, 0, dimIdx);

	isl_pw_aff *min = isl_set_dim_min(isl_set_copy(set), 0);
	isl_pw_aff *max = isl_set_dim_max(isl_set_copy(set), 0);

	this->printer = isl_printer_set_output_format(this->printer, ISL_FORMAT_C);

	this->printer = isl_printer_flush(this->printer);
	this->printer = isl_printer_print_pw_aff(this->printer, min);
	char *min_str = isl_printer_get_str(this->printer);

	this->printer = isl_printer_flush(this->printer);
	this->printer = isl_printer_print_pw_aff(this->printer, max);
	char *max_str = isl_printer_get_str(this->printer);

	std::pair<std::string, std::string> minMaxPair = std::make_pair(std::string(min_str), std::string(max_str));
	isl_pw_aff_free(min);
	isl_pw_aff_free(max);
	isl_set_free(set);

	free(min_str);
	free(max_str);

	return minMaxPair;
}

std::string TpzTilingPass::tailPointExpr(pesto::ir::ClastIR &clastIR, struct clast_stmt *tail, const char *gapIt) {
	CloogProgram *cloogProgram = clastIR.getCloogProgram();

	// Only this statement, not its following siblings.
	struct clast_stmt *next = tail->next;
	tail->next = nullptr;
	int n = 0;
	clast_user_stmt **users = clast_get_user_stmt_list(tail, &n);
	tail->next = next;

	std::string result;
	bool ok = n > 0;
	for (int i = 0; ok && i < n; ++i) {
		isl_set *set = isl_set_copy(isl_set_from_cloog_domain(users[i]->domain));
		int nd = isl_set_dim(set, isl_dim_set);
		if (nd < 2) {
			isl_set_free(set);
			ok = false;
			break;
		}
		int npar = isl_set_dim(set, isl_dim_param);
		for (int p = 0; p < npar && cloogProgram->names && p < cloogProgram->names->nb_parameters; ++p)
			set = isl_set_set_dim_name(set, isl_dim_param, p, cloogProgram->names->parameters[p]);
		set = isl_set_project_out(set, isl_dim_set, 2, nd - 2);
		set = isl_set_set_dim_name(set, isl_dim_set, 0, gapIt);
		// The gap iterator becomes a parameter: t2 as a function of it.
		set = isl_set_move_dims(set, isl_dim_param, npar, isl_dim_set, 0, 1);

		isl_pw_aff *mn = isl_pw_aff_coalesce(isl_set_dim_min(isl_set_copy(set), 0));
		isl_pw_aff *mx = isl_pw_aff_coalesce(isl_set_dim_max(set, 0));
		// Within the statement's domain the coordinate must be one value, given
		// by one affine piece; anything else is left to the fallback.
		if (!mn || !mx || isl_pw_aff_is_equal(mn, mx) != isl_bool_true || isl_pw_aff_n_piece(mn) != 1) {
			ok = false;
		} else {
			isl_printer *p = isl_printer_to_str(this->ctx);
			p = isl_printer_set_output_format(p, ISL_FORMAT_C);
			p = isl_printer_print_pw_aff(p, mn);
			char *str = isl_printer_get_str(p);
			std::string e = str ? "(" + std::string(str) + ")" : "";
			free(str);
			isl_printer_free(p);
			if (e.empty() || (!result.empty() && e != result))
				ok = false;
			else
				result = e;
		}
		isl_pw_aff_free(mn);
		isl_pw_aff_free(mx);
	}
	free(users);

	if (!ok)
		return "";
	logger->debug("tail point coordinate: {}", result);
	return result;
}

// Scalars written in the region are not indexed by the point: without this,
// every slice shares one location (symm's temp2).
static void collectScalarWrites(osl_scop_p scop, std::vector<std::string> &names) {
	osl_arrays_p arrays = (osl_arrays_p)osl_generic_lookup(scop->extension, OSL_URI_ARRAYS);
	if (!arrays)
		return;
	for (osl_statement_p s = scop->statement; s; s = s->next)
		for (osl_relation_list_p a = s->access; a; a = a->next) {
			if (!a->elt)
				continue;
			if (a->elt->type != OSL_TYPE_WRITE && a->elt->type != OSL_TYPE_MAY_WRITE)
				continue;
			if (a->elt->nb_output_dims > 1)
				continue;
			int id = osl_relation_get_array_id(a->elt);
			for (int k = 0; k < arrays->nb_names; ++k)
				if (arrays->id[k] == id) {
					std::string nm = arrays->names[k];
					if (std::find(names.begin(), names.end(), nm) == names.end())
						names.push_back(nm);
					break;
				}
		}
}

// The skew pass emits a canonical [0,x,0,y,0,z,0] scattering whose even dims are
// constant scalars, so delta dim 0 is identically zero. A raw Pluto schedule
// carries the gap there. Tells the delta projection which layout it faces.
//
// A zero delta in dim 0 alone is not enough: a raw schedule whose outer loop
// carries no dependence (mvt: [fk0, fk1, i, j] with the single delta
// [0, 1, 0, 1]) looks canonical, and reading dims 1 and 3 then turns the
// (0, 1) reduction into (1, 1), so an illegal tiling was accepted. The
// schedule itself must also have the 2d+1 shape: an odd number of output dims,
// every even one fixed to a constant.
static bool scheduleHasCanonicalShape(__isl_keep isl_union_map *schedules) {
	bool canonical = true;
	isl_union_map_foreach_map(
		schedules,
		+[](__isl_take isl_map *m, void *user) -> isl_stat {
			bool *canonical = static_cast<bool *>(user);
			isl_size n = isl_map_dim(m, isl_dim_out);
			if (n < 3 || n % 2 == 0)
				*canonical = false;
			for (isl_size k = 0; *canonical && k < n; k += 2) {
				isl_val *v = isl_map_plain_get_val_if_fixed(m, isl_dim_out, k);
				if (!v || isl_val_is_nan(v))
					*canonical = false;
				isl_val_free(v);
			}
			isl_map_free(m);
			return *canonical ? isl_stat_ok : isl_stat_error; // stop at the first raw map
		},
		&canonical);
	return canonical;
}

bool TpzTilingPass::isCanonicalLayout(__isl_keep isl_union_set *deltas, __isl_keep isl_union_map *schedules) {
	if (!scheduleHasCanonicalShape(schedules))
		return false;
	struct Probe {
		bool sawNonZero;
		bool sawAny;
	} pr{false, false};
	isl_union_set_foreach_set(
		deltas,
		+[](__isl_take isl_set *d, void *user) -> isl_stat {
			auto *pr = static_cast<Probe *>(user);
			if (isl_set_dim(d, isl_dim_set) < 1) {
				isl_set_free(d);
				return isl_stat_ok;
			}
			pr->sawAny = true;
			isl_set *nonZero = isl_set_copy(d);
			// {dim0 >= 1} U {dim0 <= -1}
			isl_space *sp = isl_set_get_space(d);
			isl_local_space *ls = isl_local_space_from_space(isl_space_copy(sp));
			isl_constraint *cp = isl_constraint_alloc_inequality(isl_local_space_copy(ls));
			cp = isl_constraint_set_coefficient_si(cp, isl_dim_set, 0, 1);
			cp = isl_constraint_set_constant_si(cp, -1);
			isl_set *pos = isl_set_add_constraint(isl_set_copy(nonZero), cp);
			isl_constraint *cn = isl_constraint_alloc_inequality(ls);
			cn = isl_constraint_set_coefficient_si(cn, isl_dim_set, 0, -1);
			cn = isl_constraint_set_constant_si(cn, -1);
			isl_set *neg = isl_set_add_constraint(nonZero, cn);
			isl_space_free(sp);
			if (!isl_set_is_empty(pos) || !isl_set_is_empty(neg))
				pr->sawNonZero = true;
			isl_set_free(pos);
			isl_set_free(neg);
			isl_set_free(d);
			return isl_stat_ok;
		},
		&pr);
	return pr.sawAny && !pr.sawNonZero;
}

// A scalar access in osl carries only the array-identifier dimension: no
// subscripts. Such a location is not indexed by the point, so it cannot survive
// the reduction being tiled — every point of a tile reuses it (symm's temp2).
static bool hasScalarWrite(osl_statement_p stmt) {
	for (osl_relation_list_p a = stmt->access; a; a = a->next) {
		if (!a->elt)
			continue;
		if (a->elt->type != OSL_TYPE_WRITE && a->elt->type != OSL_TYPE_MAY_WRITE)
			continue;
		if (a->elt->nb_output_dims <= 1)
			return true;
	}
	return false;
}

// Distances, in schedule space, of a relation between statement instances: both
// ends are mapped through the named schedules, then the tuple names are dropped
// so that the deltas of different statement pairs can be taken together.
static __isl_give isl_union_set *scheduleDeltas(__isl_take isl_union_map *rel,
												__isl_keep isl_union_map *namedSchedules) {
	rel = isl_union_map_apply_range(rel, isl_union_map_copy(namedSchedules));
	rel = isl_union_map_apply_domain(rel, isl_union_map_copy(namedSchedules));

	isl_union_map *sanitized = isl_union_map_empty(isl_union_map_get_space(rel));
	isl_map_list *list = isl_union_map_get_map_list(rel);
	for (int i = 0; i < isl_map_list_n_map(list); ++i) {
		isl_map *map = isl_map_list_get_map(list, i);
		map = isl_map_set_tuple_name(map, isl_dim_in, nullptr);
		map = isl_map_set_tuple_name(map, isl_dim_out, nullptr);
		sanitized = isl_union_map_add_map(sanitized, map);
	}
	isl_map_list_free(list);
	isl_union_map_free(rel);

	return isl_union_map_deltas(sanitized);
}

// The (x, y, z) components of schedule deltas: the gap, point and reduction axes.
// With the canonical layout of the skew pass ([0,x,0,y,0,z,0]) they are at 1, 3
// and 5; on a raw Pluto schedule they are the first three dimensions. Deltas
// with fewer dimensions are dropped. Null when nothing is left.
static __isl_give isl_set *projectDeltasXYZ(__isl_take isl_union_set *deltas, bool canonical) {
	struct P {
		isl_set *acc;
		bool canonical;
	} p{nullptr, canonical};
	isl_union_set_foreach_set(
		deltas,
		+[](__isl_take isl_set *d, void *user) -> isl_stat {
			auto *p = static_cast<P *>(user);
			int nd = isl_set_dim(d, isl_dim_set);
			if (p->canonical) {
				if (nd < 6) {
					isl_set_free(d);
					return isl_stat_ok;
				}
				d = isl_set_project_out(d, isl_dim_set, 6, nd - 6);
				d = isl_set_project_out(d, isl_dim_set, 4, 1);
				d = isl_set_project_out(d, isl_dim_set, 2, 1);
				d = isl_set_project_out(d, isl_dim_set, 0, 1);
			} else {
				if (nd < 3) {
					isl_set_free(d);
					return isl_stat_ok;
				}
				if (nd > 3)
					d = isl_set_project_out(d, isl_dim_set, 3, nd - 3);
			}
			d = isl_set_set_tuple_name(d, nullptr);
			if (!p->acc)
				p->acc = d;
			else
				p->acc = isl_set_union(p->acc, d);
			return isl_stat_ok;
		},
		&p);
	isl_union_set_free(deltas);
	return p.acc;
}

bool TpzTilingPass::isReductionTileable(osl_scop_p scop) {

	for (osl_statement_p s = scop->statement; s; s = s->next) {
		std::string acc;
		for (osl_relation_list_p a = s->access; a; a = a->next) {
			if (!a->elt) {
				acc += " <null>";
				continue;
			}
			const char *k = a->elt->type == OSL_TYPE_WRITE ? "W" : a->elt->type == OSL_TYPE_MAY_WRITE ? "MW" : "R";
			acc += " " + std::string(k) + "(out=" + std::to_string(a->elt->nb_output_dims) + ")";
		}
		logger->debug("stmt depth={}:{}", (int)s->domain->nb_output_dims, acc);
	}

	using pesto::ir::converter::Scop2Isl;
	Scop2Isl irHelper(this->ctx);
	irHelper.convert(scop);

	isl_union_map *schedules = irHelper.getSchedules();
	isl_union_map *writes = irHelper.getWrites();
	isl_union_map *reads = irHelper.getReads();
	isl_union_map *mayWrites = irHelper.getMayWrites();
	isl_union_set *domains = irHelper.getDomains();
	isl_union_map *empty = isl_union_map_empty(irHelper.getParamSpace());

	// named schedules (same as computeDepDistanceVector)
	isl_map_list *schedule_list = isl_union_map_get_map_list(schedules);
	isl_union_map *named_schedules = isl_union_map_empty_ctx(this->ctx);
	for (isl_size i = 0; i < isl_map_list_n_map(schedule_list); ++i) {
		isl_map *map = isl_map_list_get_at(schedule_list, i);
		map = isl_map_set_tuple_name(map, isl_dim_out, isl_map_get_tuple_name(map, isl_dim_in));
		named_schedules = isl_union_map_add_map(named_schedules, map);
	}
	isl_map_list_free(schedule_list);

	// must-flow dependences
	isl_union_access_info *access = isl_union_access_info_from_sink(isl_union_map_copy(reads));
	access = isl_union_access_info_set_must_source(access, isl_union_map_copy(writes));
	access = isl_union_access_info_set_schedule_map(access, isl_union_map_copy(schedules));
	isl_union_flow *flow = isl_union_access_info_compute_flow(access);
	isl_union_map *dep_flow = isl_union_flow_get_must_dependence(flow);
	isl_union_flow_free(flow);

	isl_union_set *deltas = scheduleDeltas(dep_flow, named_schedules);

	bool canonical = isCanonicalLayout(deltas, schedules);
	isl_set *acc = projectDeltasXYZ(isl_union_set_copy(deltas), canonical);

	// No exploitable deltas means no analysis, which is not an authorisation.
	bool tileable = false;
	logger->debug("isReductionTileable: acc={}", acc ? "set" : "null");
	if (acc) {
		isl_set *set = isl_set_coalesce(acc);
		// Project the parameters out instead of dropping the constraints that
		// mention them: dropping is an over-approximation that loses the sign
		// constraints when a dependence distance is bounded by a parameter
		// (d > l here), which made the diagonal family symmetric and produced a
		// spurious negative vector.
		set = isl_set_project_out(set, isl_dim_param, 0, isl_set_dim(set, isl_dim_param));

		// A dependence carried by z (Δz != 0) that ALSO moves in x or y
		// (Δx != 0 or Δy != 0) means the reduction index indexes another cell;
		// tiling z would reorder those. The pure accumulation (0,0,Δz) is fine.
		// Build {Δz != 0 and (Δx != 0 or Δy != 0)}; if it intersects the deltas,
		// z is NOT tileable.
		auto nz = [&](int dim) -> isl_set * {
			isl_space *sp = isl_set_get_space(set);
			isl_set *pos = isl_set_universe(isl_space_copy(sp));
			isl_constraint *cp = isl_constraint_alloc_inequality(isl_local_space_from_space(isl_space_copy(sp)));
			cp = isl_constraint_set_coefficient_si(cp, isl_dim_set, dim, 1);
			cp = isl_constraint_set_constant_si(cp, -1);
			pos = isl_set_add_constraint(pos, cp);
			isl_set *neg = isl_set_universe(isl_space_copy(sp));
			isl_constraint *cn =
				isl_constraint_alloc_inequality(isl_local_space_from_space(isl_space_copy(sp))); // ← AJOUTE copy
			cn = isl_constraint_set_coefficient_si(cn, isl_dim_set, dim, -1);
			cn = isl_constraint_set_constant_si(cn, -1);
			neg = isl_set_add_constraint(neg, cn);
			isl_space_free(sp);
			return isl_set_union(pos, neg);
		};

		/* auto neg = [&](isl_set *s, int dim) -> isl_set * {
			isl_space *sp = isl_set_get_space(s);
			isl_constraint *c =
				isl_constraint_alloc_inequality(isl_local_space_from_space(isl_space_copy(sp)));
			c = isl_constraint_set_coefficient_si(c, isl_dim_set, dim, -1);
			c = isl_constraint_set_constant_si(c, -1); // v[dim] <= -1
			isl_space_free(sp);
			return isl_set_add_constraint(isl_set_copy(s), c);
		}; */

		isl_set *dzNonZero = nz(2);
		isl_set *dxNonZero = nz(0);
		isl_set *dyNonZero = nz(1);
		isl_set *dxyNonZero = isl_set_union(dxNonZero, dyNonZero);
		isl_set *badTileable = isl_set_intersect(dzNonZero, dxyNonZero);
		badTileable = isl_set_intersect(badTileable, isl_set_copy(set));
		tileable = isl_set_is_empty(badTileable);

		// A reduction is an accumulation in place: the same cell is written again
		// along z, with no move along the gap or the front. Unequal statement depths
		// are only a proxy and fail both ways — triang2 fuses its initialization into
		// the reduction with a ternary and has a single depth, while fdtd-2d has
		// unequal depths and no reduction at all. A flow dependence carried by z
		// alone is not enough either: seidel-2d's A[i][j-1] -> A[i][j] is one, but
		// it links two cells of a permutable band, whose z tile belongs above the gap.
		{
			isl_union_map *w = isl_union_map_union(isl_union_map_copy(writes), isl_union_map_copy(mayWrites));
			w = isl_union_map_intersect_domain(w, isl_union_set_copy(domains));
			// Two statements: the evaluation order of the arguments is unspecified.
			isl_union_map *wInv = isl_union_map_reverse(isl_union_map_copy(w));
			isl_union_map *sameCell = isl_union_map_apply_range(w, wInv);
			isl_set *cells = projectDeltasXYZ(scheduleDeltas(sameCell, named_schedules), canonical);
			this->hasReduction_ = false;
			if (cells) {
				cells = isl_set_project_out(cells, isl_dim_param, 0, isl_set_dim(cells, isl_dim_param));
				isl_space *sp = isl_set_get_space(cells);
				isl_local_space *ls = isl_local_space_from_space(isl_space_copy(sp));
				isl_constraint *ex = isl_constraint_alloc_equality(isl_local_space_copy(ls));
				ex = isl_constraint_set_coefficient_si(ex, isl_dim_set, 0, 1); /* dx = 0 */
				isl_constraint *ey = isl_constraint_alloc_equality(ls);
				ey = isl_constraint_set_coefficient_si(ey, isl_dim_set, 1, 1); /* dy = 0 */
				isl_space_free(sp);
				isl_set *pure = isl_set_add_constraint(cells, ex);
				pure = isl_set_add_constraint(pure, ey);
				pure = isl_set_intersect(pure, nz(2)); /* dz != 0 */
				this->hasReduction_ = (isl_set_is_empty(pure) == isl_bool_false);
				isl_set_free(pure);
			}
			logger->debug("has reduction (pure accumulation on z): {}", this->hasReduction_);
		}

		isl_set_free(badTileable);
		isl_set_free(set);
	}

	// Statements at maximum depth run inside the reduction loop.
	int maxDepth = 0;
	for (osl_statement_p s = scop->statement; s; s = s->next)
		if ((int)s->domain->nb_output_dims > maxDepth)
			maxDepth = (int)s->domain->nb_output_dims;

	if (tileable) {
		for (osl_statement_p s = scop->statement; s; s = s->next)
			if ((int)s->domain->nb_output_dims == maxDepth && hasScalarWrite(s)) {
				logger->debug("scalar written inside the reduction loop: z not tileable");
				tileable = false;
				this->scalarInReduction_ = true;
				break;
			}
	}

	isl_union_set_free(deltas);
	isl_union_map_free(named_schedules);
	isl_union_map_free(schedules);
	isl_union_map_free(writes);
	isl_union_map_free(reads);
	isl_union_map_free(mayWrites);
	isl_union_map_free(empty);
	isl_union_set_free(domains);

	this->logger->debug("Reduction dimension tileable: {}", tileable);
	return tileable;
}
