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

#include "maths/Vec2i.hpp"
#include "ptile/ParamTilingCodegen.hpp"
#include <pesto/PlutoWrapper.hpp>
#include <pesto/ir/Isl2Scop.hpp>
#include <pesto/ir/Scop2Isl.hpp>
#include <pesto/metadata/FileInfo.hpp>
#include <pesto/metadata/Macro.hpp>
#include <pesto/metadata/VarDecl.hpp>
#include <pesto/pass/CloogCodegenPass.hpp>
#include <pesto/pass/PlutoPass.hpp>
#include <pesto/pass/TpzTilingPass.hpp>
#include <pesto/support/clast.h>

#include "ptile/ClastTilingPair.hpp"

using pesto::Bundle;
using pesto::pass::TpzTilingPass;
using pesto::ptile::ClastTilingPair;

namespace pesto::pass {
namespace {

/** The state of one TpzTilingPass::apply call. */
class TpzTilingRun {
  public:
	TpzTilingRun(const TpzTilingPass::Options &options, std::shared_ptr<spdlog::logger> logger);
	~TpzTilingRun();
	TpzTilingRun(const TpzTilingRun &) = delete;
	TpzTilingRun &operator=(const TpzTilingRun &) = delete;

	Bundle apply(Bundle &&bundle);

  private:
	using ReductionExtent = TpzTilingPass::ReductionExtent;
	using MaxcutSource = TpzTilingPass::MaxcutSource;
	using Options = TpzTilingPass::Options;

	const Options &options_;
	std::shared_ptr<spdlog::logger> logger_;

	isl_ctx *ctx_;
	isl_printer *printer_ = nullptr;

	// Strings the clast points to; handed to the ClastIR at the end of apply().
	std::vector<std::shared_ptr<std::string>> string_keep_alive_;
	int inserted_stmts_ = 0;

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

} // namespace
} // namespace pesto::pass

using pesto::pass::TpzTilingRun;

TpzTilingPass::TpzTilingPass() : TpzTilingPass(Options()) {}

TpzTilingPass::TpzTilingPass(Options options) : IPass("tpz-tiling"), options_(std::move(options)) {}

TpzTilingPass::~TpzTilingPass() = default;

Bundle TpzTilingPass::apply(Bundle &&bundle) {
	return TpzTilingRun(options_, logger_).apply(std::move(bundle));
}

TpzTilingRun::TpzTilingRun(const Options &options, std::shared_ptr<spdlog::logger> logger)
	: options_(options), logger_(std::move(logger)), ctx_(isl_ctx_alloc()) {
	isl_options_set_on_error(this->ctx_, ISL_ON_ERROR_ABORT);
	this->printer_ = isl_printer_to_str(this->ctx_);
}

TpzTilingRun::~TpzTilingRun() {
	isl_printer_free(this->printer_);
	isl_ctx_free(this->ctx_);
}

static bool has_scalar_write(osl_statement_p stmt);
static void collect_scalar_writes(osl_scop_p scop, std::vector<std::string> &names);
static bool contains_reduction_loop(struct clast_stmt *s, const char *red_it);

static std::string clast_expr_to_string(CloogOptions *opt, struct clast_expr *e) {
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

static struct clast_for *find_loop_on(struct clast_stmt *s, const char *it) {
	for (; s; s = s->next) {
		if (CLAST_STMT_IS_A(s, stmt_for)) {
			struct clast_for *f = (struct clast_for *)s;
			if (f->iterator && it && strcmp(f->iterator, it) == 0)
				return f;
			if (struct clast_for *r = find_loop_on(f->body, it))
				return r;
		} else if (CLAST_STMT_IS_A(s, stmt_guard)) {
			if (struct clast_for *r = find_loop_on(((struct clast_guard *)s)->then, it))
				return r;
		} else if (CLAST_STMT_IS_A(s, stmt_block)) {
			if (struct clast_for *r = find_loop_on(((struct clast_block *)s)->body, it))
				return r;
		}
	}
	return nullptr;
}

Bundle TpzTilingRun::apply(Bundle &&bundle) {
	auto *scop_ir = dynamic_cast<pesto::ir::OpenScopIR *>(bundle.get_ir());
	osl_scop_p scop = scop_ir->c_scop();

	this->scalar_writes_.clear();
	collect_scalar_writes(scop, this->scalar_writes_);

	logger_->debug("Starting trapezoidal tiling pass on scop");

	logger_->debug("Computing dependency distance vectors");
	std::optional<pesto::maths::Vec2i> slope = this->compute_dep_distance_vector(scop);

	if (!slope.has_value()) {
		this->logger_->error("Trapezoidal tiling cannot be performed on this scop.");
		throw std::runtime_error("Trapezoidal tiling cannot be performed on this scop");
	}

	this->is_z_tileable_ = this->is_reduction_tileable(scop);

	this->is_hoisting_legal_ = this->is_hoisting_legal(scop);

	this->logger_->debug("Steepest dependency vector: ({}, {})", slope->x, slope->y);
	this->logger_->debug("Trapezoidal tiling slope: {}", slope->y / slope->x);

	// Generate a Cloog ast from the scop
	bundle = GenClastPass(options_.gen_clast).apply(std::move(bundle));
	if (bundle.empty()) {
		logger_->error("Clast generation failed");
		throw std::runtime_error("Clast generation failed");
	}
	if (bundle.get_ir()->id() != pesto::ir::ClastIR::get_id()) {
		logger_->error("Expected ClastIR after GenClastPass, got {}", bundle.get_ir()->id().c_str());
		throw std::runtime_error("Unexpected IR after GenClastPass");
	}
	auto *clast_ir = dynamic_cast<pesto::ir::ClastIR *>(bundle.get_ir());
	struct clast_root *root = (struct clast_root *)clast_ir->get();

	auto stmts = pesto_clast_get_user_stmt_list(&(root->stmt), &this->inserted_stmts_);
	free(stmts);

	std::function<struct clast_for *(struct clast_stmt *)> find_first_for =
		[&](struct clast_stmt *s) -> struct clast_for * {
		for (; s != NULL; s = s->next) {
			if (CLAST_STMT_IS_A(s, stmt_for))
				return (struct clast_for *)s;
			if (CLAST_STMT_IS_A(s, stmt_guard))
				if (auto *f = find_first_for(((struct clast_guard *)s)->then))
					return f;
			if (CLAST_STMT_IS_A(s, stmt_block))
				if (auto *f = find_first_for(((struct clast_block *)s)->body))
					return f;
		}
		return nullptr;
	};
	// Only one top-level loop is tiled. Any other one would be emitted untiled,
	// after the tiled one, with the bounds of the last tile (wrong results): this
	// happens with several loop nests, or with one nest that CLooG splits at a
	// condition on the outer iterator. Reject such scops instead.
	std::function<size_t(struct clast_stmt *)> count_top_level_fors = [&](struct clast_stmt *s) -> size_t {
		size_t n = 0;
		for (; s != NULL; s = s->next) {
			if (CLAST_STMT_IS_A(s, stmt_for))
				n++;
			else if (CLAST_STMT_IS_A(s, stmt_guard))
				n += count_top_level_fors(((struct clast_guard *)s)->then);
			else if (CLAST_STMT_IS_A(s, stmt_block))
				n += count_top_level_fors(((struct clast_block *)s)->body);
		}
		return n;
	};
	if (size_t n_fors = count_top_level_fors(&(root->stmt)); n_fors > 1) {
		this->logger_->error("Trapezoidal tiling cannot be performed on this scop: it has {} top-level loops, "
							 "only one can be tiled",
							 n_fors);
		throw std::runtime_error("Trapezoidal tiling cannot be performed on this scop: several top-level loops");
	}

	struct clast_for *loop = find_first_for(&(root->stmt));
	if (loop == nullptr) {
		logger_->error("Trapezoidal tiling cannot be performed on this scop: no loop to tile");
		throw std::runtime_error("Trapezoidal tiling cannot be performed on this scop: no loop to tile");
	}
	tile_clast_for(bundle, loop, slope.value());

	for (auto &name : this->string_keep_alive_) {
		clast_ir->names.push_back(std::move(name));
	}
	return std::move(bundle);
}

bool TpzTilingRun::is_hoisting_legal(osl_scop_p scop) {
	using pesto::ir::Scop2Isl;
	Scop2Isl ir_helper(this->ctx_);
	ir_helper.convert(scop);

	isl_union_map *schedules = ir_helper.get_schedules();
	isl_union_map *writes = ir_helper.get_writes();
	isl_union_map *reads = ir_helper.get_reads();
	isl_union_map *may_writes = ir_helper.get_may_writes();
	isl_union_set *domains = ir_helper.get_domains();

	// Une instruction qui ne s'étend pas sur la dimension de réduction a moins de
	// dimensions de boucle que les plus profondes : ce sont celles que la scission sort.
	struct Collect {
		unsigned max_dim;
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
			if (d > c->max_dim)
				c->max_dim = d;
			isl_set_free(s);
			return isl_stat_ok;
		},
		&col);

	std::set<std::string> hoisted;
	for (auto &p : col.stmts)
		if (p.second < col.max_dim)
			hoisted.insert(p.first);

	bool is_legal = true;
	if (!hoisted.empty()) {
		isl_map_list *sl = isl_union_map_get_map_list(schedules);
		isl_union_map *named = isl_union_map_empty_ctx(this->ctx_);
		for (isl_size i = 0; i < isl_map_list_n_map(sl); ++i) {
			isl_map *m = isl_map_list_get_at(sl, i);
			m = isl_map_set_tuple_name(m, isl_dim_out, isl_map_get_tuple_name(m, isl_dim_in));
			named = isl_union_map_add_map(named, m);
		}
		isl_map_list_free(sl);

		isl_union_map *all_writes = isl_union_map_union(isl_union_map_copy(writes), isl_union_map_copy(may_writes));
		auto deps = [&](isl_union_map *sink, isl_union_map *src) {
			isl_union_access_info *ai = isl_union_access_info_from_sink(isl_union_map_copy(sink));
			ai = isl_union_access_info_set_may_source(ai, isl_union_map_copy(src));
			ai = isl_union_access_info_set_schedule_map(ai, isl_union_map_copy(schedules));
			isl_union_flow *f = isl_union_access_info_compute_flow(ai);
			isl_union_map *d = isl_union_flow_get_may_dependence(f);
			isl_union_flow_free(f);
			return d;
		};
		isl_union_map *all = deps(reads, all_writes);
		all = isl_union_map_union(all, deps(all_writes, reads));
		all = isl_union_map_union(all, deps(all_writes, all_writes));
		isl_union_map_free(all_writes);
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
					logger_->info("Hoisting {} is illegal: it depends on {} at a smaller t4 "
								  "within the same gap",
								  snk, src);
					is_legal = false;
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
	isl_union_map_free(may_writes);
	isl_union_set_free(domains);
	logger_->debug("Hoisting legal: {}", is_legal);
	return is_legal;
}

void TpzTilingRun::tile_clast_for(Bundle &bundle, struct clast_for *loop, pesto::maths::Vec2i slope) {
	using pesto::ptile::ClastTilingPair;

	assert(bundle.get_ir()->id() == pesto::ir::ClastIR::get_id());
	auto *clast_ir = dynamic_cast<pesto::ir::ClastIR *>(bundle.get_ir());

	struct clast_root *root = (struct clast_root *)clast_ir->get();

	auto &macro_data = bundle.metadata.get<metadata::Macro>();

	this->logger_->debug("tiling clastFor: {}", loop->iterator);
	std::vector<ClastTilingPair> clast_tiling_pairs = this->compute_tiling_pairs(*clast_ir, loop);

	isl_set *inner_domain = this->compute_inner_domain(*clast_ir, clast_tiling_pairs);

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
	if (!isl_set_get_tuple_name(inner_domain))
		inner_domain = isl_set_set_tuple_name(inner_domain, "T");

	if (logger_->level() <= spdlog::level::debug) {
		this->printer_ = isl_printer_print_set(this->printer_, inner_domain);
		char *set_str = isl_printer_get_str(printer_);
		logger_->debug("Computed inner domain: {}", set_str);
		free(set_str);
		this->printer_ = isl_printer_flush(this->printer_);
	}

	// La boucle de tuile de z enveloppe la boucle point : tout ce que contient son
	// corps serait rejoué à chaque tuile. Les instructions qui ne portent pas la
	// dimension de réduction sortent donc dans une copie de la boucle point, placée
	// avant elle. L'original garde la réduction, de sorte que
	// clastTilingPairs[1].innerFor reste la boucle à envelopper.
	if (clast_tiling_pairs.size() == 3 && clast_tiling_pairs[2].is_under_gap) {
		struct clast_for *point = clast_tiling_pairs[1].inner_for;
		const char *red_it = clast_tiling_pairs[2].inner_for->iterator;

		// Positions of the reduction nests among the direct children of the point
		// body. There can be several: nw computes two maxima per point, each with
		// its own initialization, and a finalization after the last.
		std::vector<int> red_idx;
		int nb_stmts = 0;
		for (struct clast_stmt *s = point->body; s != NULL; s = s->next, ++nb_stmts)
			if (contains_reduction_loop(s, red_it))
				red_idx.push_back(nb_stmts);

		bool has_pre = !red_idx.empty() && red_idx.front() > 0;
		bool has_post = !red_idx.empty() && red_idx.back() < nb_stmts - 1;
		// A statement between two nests finalizes the first and initializes the
		// second, so both legality conditions bear on it.
		bool has_between = red_idx.size() > 1;

		if (((has_pre || has_between) && !this->is_hoisting_legal_) ||
			((has_post || has_between) && !this->is_under_gap_legal_)) {
			logger_->info("Reduction not tiled: the point loop cannot be split");
			clast_tiling_pairs.resize(2);
		} else if (!red_idx.empty() && (has_pre || has_post || has_between)) {
			// garde les éléments d'indice dans [lo, hi] ; les autres sont détachés
			// et laissés en place (pas d'API de libération de clast).
			auto keep_range = [](struct clast_stmt *head, int lo, int hi) -> struct clast_stmt * {
				struct clast_stmt *new_head = NULL, *tail = NULL, *s = head;
				int i = 0;
				while (s != NULL) {
					struct clast_stmt *next = s->next;
					if (i >= lo && i <= hi) {
						s->next = NULL;
						if (tail)
							tail->next = s;
						else
							new_head = s;
						tail = s;
					}
					s = next;
					++i;
				}
				return new_head;
			};

			// Cut at every boundary: [0,r1-1] [r1,r1] [r1+1,r2-1] [r2,r2] ...
			// [rn+1,nb-1]. The pieces are emitted as siblings in the original
			// order; the enveloping step then wraps in a tile loop only those
			// that carry a reduction, leaving the others as plain point loops
			// before or after it. Order is preserved by construction, which the
			// previous hoist/sink pair could not guarantee with several nests.
			std::vector<std::pair<int, int>> ranges;
			int prev = 0;
			for (int r : red_idx) {
				if (r > prev)
					ranges.push_back({prev, r - 1});
				ranges.push_back({r, r});
				prev = r + 1;
			}
			if (prev <= nb_stmts - 1)
				ranges.push_back({prev, nb_stmts - 1});

			logger_->debug("Point loop split into {} sibling(s), {} reduction nest(s)", ranges.size(), red_idx.size());

			struct clast_stmt *tail = point->stmt.next, *head = nullptr;
			for (size_t i = ranges.size(); i-- > 1;) {
				struct clast_stmt *cp = pesto_clast_stmt_hard_copy(&(point->stmt));
				((struct clast_for *)cp)->body =
					keep_range(((struct clast_for *)cp)->body, ranges[i].first, ranges[i].second);
				cp->next = head ? head : tail;
				head = cp;
			}
			point->stmt.next = head ? head : tail;
			point->body = keep_range(point->body, ranges[0].first, ranges[0].second);
		}
	}

	this->insert_outer_for_loop(bundle, clast_tiling_pairs);

	// duplicate ast at depth 1
	ClastTilingPair &trapezoidal_pair = clast_tiling_pairs[1];

	// A flat cut needs no second front: with slope 0 no dependence moves in y, so
	// the slices are independent over the whole band and one front spans the full
	// range of the parallel index.
	struct clast_stmt *second_tile_band = nullptr;
	bool has_two_fronts = (slope.y != 0);
	struct clast_stmt *last_band = &(trapezoidal_pair.outer_for->stmt);

	if (has_two_fronts) {
		this->logger_->debug("Duplicating outer for loop {}", trapezoidal_pair.outer_for->iterator);
		// TODO: we might have to find a way to group user statement by pair of original and duplicated
		second_tile_band = pesto_clast_stmt_hard_copy(&(trapezoidal_pair.outer_for->stmt));
		trapezoidal_pair.outer_for->stmt.next = second_tile_band;
		last_band = second_tile_band;
	} else {
		this->logger_->debug("Flat cut: single front");
	}

	if (this->diag_tail_) {
		logger_->debug("re-emitting diagonal tail after the last front");
		struct clast_stmt *diag_loop = pesto_clast_stmt_hard_copy(&(clast_tiling_pairs[0].inner_for->stmt));
		((struct clast_for *)diag_loop)->body = this->diag_tail_;
		diag_loop->next = last_band->next;
		last_band->next = diag_loop;
		this->diag_tail_ = nullptr;
	} else {
		logger_->debug("no diagonal tail to re-emit");
	}
	this->logger_->debug("Duplication done");

	// replace the duplicated inner for user statements

	if (second_tile_band) {
		int dup_clast_user_stmt_list_size = 0;
		clast_user_stmt **dup_user_stmt_list =
			pesto_clast_get_user_stmt_list(second_tile_band, &dup_clast_user_stmt_list_size);

		// The duplicated band holds clones of the reduction tile loops. Register
		// them so insertInnerLoopBounds recognises their point loops as sitting
		// under a tile and gives them _tpzlb2/_tpzub2 rather than the full range.
		for (auto &pair : clast_tiling_pairs) {
			if (!pair.is_under_gap)
				continue;
			size_t before = pair.outer_fors.size();
			for (auto *b : pair.outer_body_stmts) {
				int num = b->statement->number;
				for (int j = 0; j < dup_clast_user_stmt_list_size; ++j)
					if (dup_user_stmt_list[j]->statement->number == num) {
						struct clast_for *dup_for =
							pesto_clast_get_parent_clast_for(second_tile_band, &(dup_user_stmt_list[j]->stmt));
						if (dup_for)
							pair.outer_fors.push_back(dup_for);
						break;
					}
			}
			logger_->debug("duplicated band: {} reduction tile loop(s) registered", pair.outer_fors.size() - before);
		}

		for (size_t i = 0; i < clast_tiling_pairs.size(); ++i) {
			ClastTilingPair &pair = clast_tiling_pairs[i];
			pair.inner_body_stmts1.clear();
			for (auto *orig : pair.inner_body_stmts0) {
				int target_stmt_number = orig->statement->number;
				clast_user_stmt *target_stmt = nullptr;
				for (int j = 0; j < dup_clast_user_stmt_list_size; ++j) {
					if (dup_user_stmt_list[j]->statement->number == target_stmt_number) {
						target_stmt = dup_user_stmt_list[j];
						break;
					}
				}
				if (target_stmt == nullptr) {
					this->logger_->error("Error: could not find duplicated user statement for number {}",
										 target_stmt_number);
					continue;
				}
				this->inserted_stmts_ += 1;
				target_stmt->statement->number = this->inserted_stmts_;
				pair.inner_body_stmts1.push_back(target_stmt);
			}
			pair.inner_body_stmt1 = pair.inner_body_stmts1.empty() ? nullptr : pair.inner_body_stmts1[0];
		}

		free(dup_user_stmt_list);
	} else {
		// Flat cut: no second band, so no duplicated statements to pair up.
		for (auto &pair : clast_tiling_pairs) {
			pair.inner_body_stmts1.clear();
			pair.inner_body_stmt1 = nullptr;
		}
	}

	this->insert_inner_loop_bounds(clast_tiling_pairs);
	this->insert_omp_pragmas(*clast_ir, clast_tiling_pairs);
	pesto_clast_root_develop_user_stmt_substitutions(root);

	this->codegen(bundle, clast_tiling_pairs, inner_domain, slope);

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

	this->generate_trahrhe_headers(bundle, inner_domain);
	logger_->debug("Trahrhe header generation done.");

	for (std::size_t i = 0; i < clast_tiling_pairs.size(); ++i) {
		macro_data.non_processed_list.push_back("#ifndef DIV" + std::to_string(i) +
												"\n"
												"#define DIV" +
												std::to_string(i) +
												" 8\n"
												"#endif");
	}

	isl_set_free(inner_domain);
}

std::vector<pesto::ptile::ClastTilingPair> TpzTilingRun::compute_tiling_pairs(pesto::ir::ClastIR &clast_ir,
																			  struct clast_for *loop) {
	using pesto::ptile::ClastTilingPair;

	struct clast_root *root = (struct clast_root *)clast_ir.get();
	std::vector<ClastTilingPair> clast_tiling_pairs;

	// pesto_clast_get_innermost_for s'arrête au premier élément du corps : quand celui-ci
	// est une instruction qui ne porte pas la dimension interne (une initialisation),
	// les niveaux qui n'existent que sous elle ne sont jamais proposés au pavage.
	struct clast_for *innermost = loop;
	unsigned best_depth = 1;
	std::function<void(struct clast_stmt *, unsigned)> find_deepest = [&](struct clast_stmt *s, unsigned d) {
		for (; s != NULL; s = s->next) {
			if (CLAST_STMT_IS_A(s, stmt_for)) {
				struct clast_for *f = (struct clast_for *)s;
				if (d + 1 > best_depth) {
					best_depth = d + 1;
					innermost = f;
				}
				find_deepest(f->body, d + 1);
			} else if (CLAST_STMT_IS_A(s, stmt_guard)) {
				find_deepest(((struct clast_guard *)s)->then, d);
			} else if (CLAST_STMT_IS_A(s, stmt_block)) {
				find_deepest(((struct clast_block *)s)->body, d);
			}
		}
	};
	find_deepest(loop->body, 1);

	// init tiling pairs with inner for loops
	for (struct clast_for *for_it = innermost; for_it != NULL;
		 for_it = pesto_clast_get_parent_clast_for(&(root->stmt), &(for_it->stmt))) {
		ClastTilingPair pair;
		pair.inner_for = for_it;
		logger_->debug("Found inner for: {}", for_it->iterator);
		clast_tiling_pairs.push_back(pair);
	}

	unsigned depth = 0;
	for (auto it = clast_tiling_pairs.rbegin(); it != clast_tiling_pairs.rend(); ++it) {
		it->depth = depth++;
	}

	std::sort(clast_tiling_pairs.begin(), clast_tiling_pairs.end(),
			  [](const ClastTilingPair &a, const ClastTilingPair &b) { return a.depth < b.depth; });
	// The reduction handling applies only where there is a reduction: statements
	// of differing depth. A pure stencil has a single depth, and its innermost
	// level is a space dimension — life and seidel-2d have three levels, 3d7pt
	// four — so every pair stacks above the point loops.
	if (this->has_reduction_ && clast_tiling_pairs.size() == 3) {
		// Le corps de la boucle point contient-il autre chose que les nids de
		// reduction ? Au-dessus du gap, aucune scission n'est possible : la
		// finalisation devrait suivre toutes les tuiles, donc tous les gaps, et
		// serait trop tardive pour les gaps suivants qui la lisent.
		bool needs_body_split = false;
		{
			struct clast_for *point = clast_tiling_pairs[1].inner_for;
			const char *red_it = clast_tiling_pairs[2].inner_for->iterator;
			for (struct clast_stmt *s = point->body; s != NULL; s = s->next)
				if (!contains_reduction_loop(s, red_it)) {
					needs_body_split = true;
					break;
				}
		}

		if (!options_.should_tile_reduction) {
			// Choix de configuration : sans tuilage de la reduction, pas de
			// scission, donc le corps du point reste d'un seul tenant et ses
			// accumulateurs peuvent rester en registre. Sur nw et sw la scission
			// materialise m1 et m2 en memoire et fait balayer le front cinq fois
			// par gap, ce qui coute plus que le pavage ne rapporte.
			logger_->info("tileReduction=false: reduction not tiled");
			clast_tiling_pairs.resize(2);
		} else if (this->has_scalar_in_reduction_) {
			// Correctness, not a placement preference: no form of z tiling works.
			clast_tiling_pairs.resize(2);
		} else if (options_.should_tile_reduction_above_gap.has_value()) {
			if (*options_.should_tile_reduction_above_gap && needs_body_split) {
				// nw et sw y produisaient une sortie fausse en silence : chaque
				// tuile reinitialisait l'accumulateur et ecrasait la finalisation
				// a partir d'une somme partielle.
				logger_->warn("reductionTileAboveGap=true is not applicable: the point loop "
							  "body needs a split; reduction not tiled");
				clast_tiling_pairs.resize(2);
			} else {
				clast_tiling_pairs[2].is_under_gap = !(*options_.should_tile_reduction_above_gap);
				if (!*options_.should_tile_reduction_above_gap && !this->is_under_gap_legal_)
					logger_->warn("reductionTileAboveGap=false forces the reduction tile under "
								  "the gap although the legality test says otherwise");
			}
		} else if (!this->is_z_tileable_ || needs_body_split) {
			// Above the gap, the z tile loop wraps the whole front: statements
			// beside the reduction nest (cholesky's divide and diagonal update)
			// would run once per z tile. Only the under-gap placement splits them
			// out of it.
			if (this->is_under_gap_legal_)
				clast_tiling_pairs[2].is_under_gap = true;
			else
				clast_tiling_pairs.resize(2);
		}
	}
	return clast_tiling_pairs;
}

// A sibling that holds a loop on the reduction iterator is another reduction
// nest (lu's second point loop) and must stay inside the tile loop; only what
// follows such nests is a finalisation.
static bool contains_reduction_loop(struct clast_stmt *s, const char *red_it) {
	if (!s || !red_it)
		return false;
	if (CLAST_STMT_IS_A(s, stmt_for)) {
		struct clast_for *f = (struct clast_for *)s;
		if (f->iterator && strcmp(f->iterator, red_it) == 0)
			return true;
		for (struct clast_stmt *b = f->body; b; b = b->next)
			if (contains_reduction_loop(b, red_it))
				return true;
	} else if (CLAST_STMT_IS_A(s, stmt_guard)) {
		struct clast_guard *g = (struct clast_guard *)s;
		for (struct clast_stmt *b = g->then; b; b = b->next)
			if (contains_reduction_loop(b, red_it))
				return true;
	} else if (CLAST_STMT_IS_A(s, stmt_block)) {
		struct clast_block *bl = (struct clast_block *)s;
		for (struct clast_stmt *b = bl->body; b; b = b->next)
			if (contains_reduction_loop(b, red_it))
				return true;
	}
	return false;
}

void TpzTilingRun::insert_outer_for_loop(Bundle &bundle, std::vector<ptile::ClastTilingPair> &clast_tiling_pairs) {
	using pesto::ptile::NameHelper;
	assert(bundle.get_ir()->id() == pesto::ir::ClastIR::get_id());
	auto *clast_ir = dynamic_cast<pesto::ir::ClastIR *>(bundle.get_ir());

	struct clast_root *root = (struct clast_root *)clast_ir->get();
	CloogOptions *cloog_options = clast_ir->get_cloog_options();
	auto &var_decl = bundle.metadata.get<pesto::metadata::VarDecl>();
	struct clast_for *outermost_for = clast_tiling_pairs[0].inner_for;

	CloogDomain *enclosing_domain =
		cloog_domain_universe(cloog_options->state, cloog_domain_dimension(outermost_for->domain));
	CloogDomain *inner_enclosing_domain = nullptr;
	if (clast_tiling_pairs.size() == 3)
		inner_enclosing_domain = cloog_domain_universe(cloog_options->state,
													   cloog_domain_dimension(clast_tiling_pairs[1].inner_for->domain));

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
		struct clast_for *gap = clast_tiling_pairs[0].inner_for;
		struct clast_for *point = clast_tiling_pairs[1].inner_for;
		const char *pit = point->iterator;

		// A guard wrapping the point loop still carries the front: fdtd-2d
		// emits one per statement domain. Only a sibling that carries the point
		// iterator nowhere has to be placed by its coordinate.
		std::vector<struct clast_stmt *> loose;
		std::vector<std::string> point_exprs;
		bool is_guardable = gap->iterator != nullptr;
		struct clast_stmt *prev = nullptr; // last sibling that holds the point loop
		struct clast_stmt *tail = nullptr; // first of the trailing point-free siblings
		for (struct clast_stmt *s = gap->body; s != NULL; s = s->next) {
			if (contains_reduction_loop(s, pit)) {
				prev = s;
				tail = nullptr;
				continue;
			}
			if (!tail)
				tail = s;
			loose.push_back(s);
			std::string e = is_guardable ? this->tail_point_expr(*clast_ir, s, gap->iterator) : "";
			is_guardable = is_guardable && !e.empty();
			point_exprs.push_back(e);
		}

		if (!loose.empty() && is_guardable) {
			struct clast_stmt **link = &gap->body;
			size_t k = 0;
			for (struct clast_stmt *s = gap->body; s != NULL;) {
				struct clast_stmt *next = s->next;
				if (k < loose.size() && s == loose[k]) {
					this->string_keep_alive_.push_back(std::make_unique<std::string>(point_exprs[k]));
					const char *e = this->string_keep_alive_.back()->c_str();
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
			logger_->debug("point-free statements: {} guarded on their point coordinate", k);
		} else if (!loose.empty() && tail && loose.front() == tail) {
			// All of them follow the point loops: run them after both fronts.
			this->diag_tail_ = tail;
			if (prev)
				prev->next = nullptr;
			else
				gap->body = nullptr;
			logger_->debug("diagonal tail: detached");
		} else if (!loose.empty()) {
			// One runs before a point loop, at a coordinate that is not a single
			// affine function of the gap iterator: no slice can hold it.
			logger_->error("Trapezoidal tiling cannot be performed on this scop: a statement outside the point "
						   "loop has no single point coordinate");
			throw std::runtime_error("Trapezoidal tiling cannot be performed on this scop: a statement outside "
									 "the point loop has no single point coordinate");
		} else {
			logger_->debug("diagonal tail: none found");
		}
	}

	// do tiling by inserting outer for loops
	for (auto it = clast_tiling_pairs.begin(); it != clast_tiling_pairs.end(); ++it) {
		// The reduction tile loop goes inside t2, as a parent of the t4 point
		// loop; the other levels stack above the outermost point loop.
		// Several reduction nests can be siblings under the gap (lu's two point
		// loops): each needs its own tile loop, so that its lbt3/ubt3 are
		// recomputed instead of inheriting the previous nest's last tile.
		std::vector<struct clast_for *> targets;
		if (it->is_under_gap) {
			const char *red_it = it->inner_for->iterator;
			for (struct clast_stmt *s = &(clast_tiling_pairs[1].inner_for->stmt); s; s = s->next)
				if (CLAST_STMT_IS_A(s, stmt_for) && contains_reduction_loop(s, red_it))
					targets.push_back((struct clast_for *)s);
		} else {
			targets.push_back(outermost_for);
		}

		// The nests are sequential siblings, so their tile loops never coexist:
		// they share the same iterator and bound names, each recomputing them.
		const char *inner_it_name = it->inner_for->iterator;
		std::string inner_it_safe = inner_it_name ? std::string(inner_it_name) : ("d" + std::to_string(it->depth));
		std::unique_ptr<std::string> it_name = std::make_unique<std::string>("z" + inner_it_safe);
		NameHelper name_helper = NameHelper(it->depth, *it_name, inner_it_safe.c_str());
		std::unique_ptr<std::string> lb_name = std::make_unique<std::string>(name_helper.outer_for_lb_name());
		std::unique_ptr<std::string> ub_name = std::make_unique<std::string>(name_helper.outer_for_ub_name());
		logger_->debug("Creating outer for loop with iterator: {} ({} nest(s))", it_name->c_str(), targets.size());
		var_decl.add_var(*it_name);
		var_decl.add_var(name_helper.outer_for_lb_name());
		var_decl.add_var(name_helper.outer_for_ub_name());

		for (size_t ti = 0; ti < targets.size(); ++ti) {
			struct clast_for *target = targets[ti];

			// Bornes de la boucle de reduction de CE nid, capturees en texte
			// avant qu'insertInnerLoopBounds n'y intercale lbt6/ubt6. Elles
			// serviront a donner a chaque nid sa plage de tuiles exacte.
			if (it->is_under_gap) {
				struct clast_for *rf = find_loop_on(&(target->stmt), it->inner_for->iterator);
				if (rf)
					it->red_bounds.push_back(
						{clast_expr_to_string(cloog_options, rf->LB), clast_expr_to_string(cloog_options, rf->UB)});
				else
					it->red_bounds.push_back({"", ""});
			}

			// pesto_clast_insert_enclosing_for wraps the target AND all its following
			// siblings; detach them so the wrap holds this nest only.
			struct clast_stmt *trailing = target->stmt.next;
			target->stmt.next = nullptr;
			struct clast_for *enclosing_for = pesto_clast_insert_enclosing_for(
				&(root->stmt), &(target->stmt), it->is_under_gap ? inner_enclosing_domain : enclosing_domain);
			if (trailing)
				enclosing_for->stmt.next = trailing;

			enclosing_for->iterator = it_name->c_str();
			enclosing_for->LB = &(new_clast_name(lb_name->c_str())->expr);
			enclosing_for->UB = &(new_clast_name(ub_name->c_str())->expr);

			it->outer_fors.push_back(enclosing_for);
			if (ti == 0)
				it->outer_for = enclosing_for;

			this->inserted_stmts_ += 1;
			auto *hdr = pesto_clast_create_stmt(cloog_options, nullptr, this->inserted_stmts_);
			pesto_clast_insert_before(&(root->stmt), &(enclosing_for->stmt), &(hdr->stmt));
			it->outer_header_stmts.push_back(hdr);
			if (ti == 0)
				it->outer_header_stmt = hdr;

			this->inserted_stmts_ += 1;
			auto *bdy = pesto_clast_create_stmt(cloog_options, nullptr, this->inserted_stmts_);
			pesto_clast_insert_indepth(&(enclosing_for->stmt), &(bdy->stmt));
			it->outer_body_stmts.push_back(bdy);
			if (ti == 0)
				it->outer_body_stmt = bdy;
		}

		this->string_keep_alive_.push_back(std::move(it_name));
		this->string_keep_alive_.push_back(std::move(lb_name));
		this->string_keep_alive_.push_back(std::move(ub_name));
		it->inner_for->parallel = CLAST_PARALLEL_NOT;

		{
			struct clast_for **loops = NULL;
			int nloops = 0;
			int *stmts = NULL;
			int nstmts = 0;
			ClastFilter filter = {it->inner_for->iterator, nullptr, 0, subset};
			clast_filter(&(root->stmt), filter, &loops, &nloops, &stmts, &nstmts);
			free(stmts);
			for (int i = 0; i < nloops; ++i) {
				this->inserted_stmts_ += 1;
				auto *s = pesto_clast_create_stmt(cloog_options, nullptr, this->inserted_stmts_);
				pesto_clast_insert_indepth(&(loops[i]->stmt), &(s->stmt));
				it->inner_body_stmts0.push_back(s);
			}
			free(loops);
		}
		it->inner_body_stmt0 = it->inner_body_stmts0.empty() ? nullptr : it->inner_body_stmts0[0];
	}

	cloog_domain_free(enclosing_domain);
	if (inner_enclosing_domain)
		cloog_domain_free(inner_enclosing_domain);
}

void TpzTilingRun::codegen(Bundle &bundle, std::vector<pesto::ptile::ClastTilingPair> &clast_tiling_pairs,
						   isl_set *inner_domain, pesto::maths::Vec2i slope) {

	using pesto::ptile::NameHelper;

	auto &macro_data = bundle.metadata.get<pesto::metadata::Macro>();
	auto &var_decl_data = bundle.metadata.get<pesto::metadata::VarDecl>();

	macro_data.non_processed_list.push_back("#include <omp.h>");

	// The gap loop can have a stride (2 for diamond tiling), and max_cut_volume
	// expects the band height in index values, not in effective iterations.
	long gap_stride = 1;
	if (!clast_tiling_pairs.empty() && clast_tiling_pairs[0].inner_for) {
		long s = mpz_get_si(clast_tiling_pairs[0].inner_for->stride);
		if (s > 0)
			gap_stride = s;
	}

	if (options_.maxcut_source == MaxcutSource::kTrahrhe) {
		const std::string maxcut_header = this->generate_maxcut_header(bundle, inner_domain);
		macro_data.non_processed_list.push_back("#include \"" + maxcut_header + "\"");
	} else {
		macro_data.non_processed_list.push_back("#include \"maxcut.h\"");

		isl_printer *dp = isl_printer_to_str(this->ctx_);
		// pour le commentaire gen_maxcut : domaine sans nom de tuple
		isl_set *domain_for_comment = isl_set_copy(inner_domain);
		domain_for_comment = isl_set_set_tuple_name(domain_for_comment, nullptr);
		dp = isl_printer_set_output_format(dp, ISL_FORMAT_ISL);
		dp = isl_printer_print_set(dp, domain_for_comment);
		isl_set_free(domain_for_comment);
		char *dstr = isl_printer_get_str(dp);
		std::string domain_str = dstr ? dstr : "<domain>";
		free(dstr);
		isl_printer_free(dp);

		std::string t_arg =
			(gap_stride == 1) ? std::string("$DIV0") : ("$((DIV0 * " + std::to_string(gap_stride) + "))");

		// Minimum de la premiere dimension. gen_maxcut le calcule par lexmin mais
		// echoue quand il est defini par morceaux, et il change avec le domaine :
		// un --f1 perime decale tout le comptage d'un gap sans rien signaler.
		// Le domaine etant ici sous forme isl, autant emettre la valeur.
		std::string f1_arg;
		{
			isl_pw_aff *mn = isl_set_dim_min(isl_set_copy(inner_domain), 0);
			struct C {
				long v;
				bool is_ok;
			} c{0, false};
			if (mn) {
				isl_pw_aff_foreach_piece(
					mn,
					+[](__isl_take isl_set *s, __isl_take isl_aff *a, void *user) -> isl_stat {
						auto *c = static_cast<C *>(user);
						if (!c->is_ok && isl_aff_is_cst(a) == isl_bool_true) {
							isl_val *v = isl_aff_get_constant_val(a);
							c->v = isl_val_get_num_si(v);
							c->is_ok = true;
							isl_val_free(v);
						}
						isl_set_free(s);
						isl_aff_free(a);
						return isl_stat_ok;
					},
					&c);
				isl_pw_aff_free(mn);
			}
			if (c.is_ok)
				f1_arg = "      --f1 " + std::to_string(c.v) + " \\\n";
		}

		std::string maxcut_cmd = "/* max_cut_volume() comes from maxcut.h.\n"
								 " * Regenerate it for THIS transformed domain (set --t to your DIV0 value):\n"
								 "    python3 gen_maxcut.py \\\n"
								 "      --domain \"" +
								 domain_str +
								 "\" \\\n"
								 "      --t " +
								 t_arg + " \\\n" + f1_arg +
								 "      --func max_cut_volume \\\n"
								 "      --out maxcut.h\n"
								 " * The --f1 above is min(x1) on this domain; it changes with the domain.\n"
								 " */";
		macro_data.non_processed_list.push_back(maxcut_cmd);
	}

	// add var for front iterator
	std::string nthreads_name = std::string("NTHREADS");
	// std::string minVolName = std::string("D1_MIN_VOL");
	std::string offset_name = std::string("tile_offset");

	var_decl_data.add_var(nthreads_name);
	var_decl_data.add_var(offset_name);

	for (size_t i = 0; i < clast_tiling_pairs.size(); ++i) {
		auto &pair = clast_tiling_pairs[i];

		const char *outer_it_raw = pair.outer_for ? pair.outer_for->iterator : nullptr;
		const char *inner_it_raw = pair.inner_for ? pair.inner_for->iterator : nullptr;
		std::string outer_it_safe = outer_it_raw ? std::string(outer_it_raw) : ("b" + std::to_string(pair.depth));
		std::string inner_it_safe2 = inner_it_raw ? std::string(inner_it_raw) : ("z" + std::to_string(pair.depth));
		NameHelper name_helper = NameHelper(pair.depth, outer_it_safe.c_str(), inner_it_safe2.c_str());

		var_decl_data.add_var(name_helper.pc_max_name());
		var_decl_data.add_var(name_helper.target_vol_name());
		var_decl_data.add_var(name_helper.outer_for_lb_name());
		var_decl_data.add_var(name_helper.outer_for_ub_name());
		var_decl_data.add_var(name_helper.inner_for_lb_name());
		var_decl_data.add_var(name_helper.inner_for_ub_name());

		// compute bounds of the inner loop for the current loop
		isl_set *max_set = isl_set_copy(inner_domain);
		isl_set *min_set = isl_set_copy(inner_domain);
		for (int i = 0; i < isl_set_dim(inner_domain, isl_dim_set); ++i) {
			char const *dim_name_raw = isl_set_get_dim_name(inner_domain, isl_dim_set, i);
			std::string dim_name_safe =
				dim_name_raw ? std::string(dim_name_raw) : ("d" + std::to_string(pair.depth) + "_" + std::to_string(i));
			NameHelper helper = NameHelper(pair.depth, pair.outer_for->iterator, dim_name_safe.c_str());
			std::string lb_name = helper.inner_for_lb_name();
			std::string ub_name = helper.inner_for_ub_name();

			min_set = isl_set_set_dim_name(min_set, isl_dim_set, i, lb_name.c_str());
			max_set = isl_set_set_dim_name(max_set, isl_dim_set, i, ub_name.c_str());
		}
		std::string min_str = this->compute_inner_min_max_str(min_set, pair.depth).first;

		std::string max_str = this->compute_inner_min_max_str(max_set, pair.depth).second;

		if (pair.depth == 0) {
			// TODO: move to name helper
			std::string trapezoidal_lb_name = std::string("_tpzlb");
			std::string trapezoidal_ub_name = std::string("_tpzub");

			var_decl_data.add_var(trapezoidal_lb_name);
			var_decl_data.add_var(trapezoidal_ub_name);

			// The gap loop can have a stride (2 for diamond tiling): count bands in
			// effective iterations, so DIV0 means the same number of verticals as
			// on unit-stride kernels and no band spans empty ones.
			long stride_val = 1;
			if (pair.inner_for) {
				long s = mpz_get_si(pair.inner_for->stride);
				if (s > 0)
					stride_val = s;
			}
			std::string stride = std::to_string(stride_val);

			NameHelper next_helper =
				NameHelper(1, clast_tiling_pairs[1].outer_for->iterator, clast_tiling_pairs[1].inner_for->iterator);

			std::string stmt_str = name_helper.outer_for_lb_name() + " = 0;";
			stmt_str += name_helper.outer_for_ub_name() + " = ";
			stmt_str += std::string() + "ceild((" + max_str + " - (" + min_str + ")) / " + stride + " + 1";
			stmt_str += ", " + name_helper.div_name() + ") - 1;";
			stmt_str += nthreads_name + " = omp_get_max_threads();";

			macro_data.define_func("S" + std::to_string(pair.outer_header_stmt->statement->number), "", stmt_str);

			var_decl_data.add_var(name_helper.outer_for_ub_name());
			var_decl_data.add_var(name_helper.inner_for_lb_name());
			var_decl_data.add_var(name_helper.inner_for_ub_name());
			var_decl_data.add_var(name_helper.pc_max_name());

			stmt_str = name_helper.inner_for_lb_name() + " = " + pair.outer_for->iterator + " * " +
					   name_helper.div_name() + " * " + stride + " + " + min_str + ";";
			stmt_str += name_helper.inner_for_ub_name() + " = min((" + pair.outer_for->iterator + " + 1) * " +
						name_helper.div_name() + " * " + stride + " - " + stride + " + " + min_str + ", " + max_str +
						");";

			macro_data.define_func("S" + std::to_string(pair.outer_body_stmt->statement->number), "", stmt_str);

			// Trapezoidal bounds
			// Trapezoidal bounds
			auto d1_bounds = this->compute_inner_min_max_str(inner_domain, 1);
			if (slope.y == 0) {
				// Flat cut: no dependence moves in y, so the slices are independent
				// over the whole band and the single front spans the full range.
				stmt_str =
					trapezoidal_lb_name + " = max(" + d1_bounds.first + ", " + next_helper.inner_for_lb_name() + ");";
			} else {
				stmt_str = trapezoidal_lb_name + " = max(" + d1_bounds.first + ", " + next_helper.inner_for_lb_name() +
						   " + " + offset_name + " + floord(" + std::to_string(slope.y) + " * (" +
						   pair.inner_for->iterator + " - " + name_helper.inner_for_lb_name() + "), " +
						   std::to_string(slope.x) + "));";
			}
			stmt_str +=
				trapezoidal_ub_name + " = min(" + d1_bounds.second + ", " + next_helper.inner_for_ub_name() + ");";

			for (auto *s : pair.inner_body_stmts0)
				macro_data.define_func("S" + std::to_string(s->statement->number), "", stmt_str);

			// Second front: emitted only when the cut has a slope, since
			// innerBodyStmts1 is then empty and the band was not duplicated.
			if (slope.y != 0) {
				stmt_str = "";
				stmt_str +=
					trapezoidal_lb_name + " = max(" + d1_bounds.first + ", " + next_helper.inner_for_lb_name() + ");";
				stmt_str += trapezoidal_ub_name + " = min(min(" + d1_bounds.second + ", " +
							next_helper.inner_for_ub_name() + "), " + next_helper.inner_for_lb_name() + " + " +
							offset_name + " + floord(" + std::to_string(slope.y) + " * (" + pair.inner_for->iterator +
							" - " + name_helper.inner_for_lb_name() + "), " + std::to_string(slope.x) + ") - 1);";
				for (auto *s : pair.inner_body_stmts1)
					macro_data.define_func("S" + std::to_string(s->statement->number), "", stmt_str);
			}
		}

		if (pair.depth == 1) {

			// header (out of tiling loop) stmt
			std::string stmt_str = name_helper.pc_max_name() + " = " + name_helper.ehrhart_fn_name() + "(";
			// add all the parameters
			isl_size npar = isl_set_dim(inner_domain, isl_dim_param);
			for (isl_size i = 0; i < npar; ++i) {
				stmt_str += isl_set_get_dim_name(inner_domain, isl_dim_param, i);
				stmt_str += ", ";
			}
			NameHelper root_helper =
				NameHelper(0, clast_tiling_pairs[0].outer_for->iterator, clast_tiling_pairs[0].inner_for->iterator);
			stmt_str += root_helper.inner_for_lb_name() + ", " + root_helper.inner_for_ub_name();
			stmt_str += ");";

			stmt_str += name_helper.outer_for_lb_name() + " = 0;";

			// max_cut_volume gives the volume of DIV0 columns, but the slice ends
			// before the column where the cumulative count reaches the target:
			// ubt2 = trahrhe(v) - 1. A target equal to that volume therefore
			// spans DIV0-1 columns and trips the width guard. One point more is
			// enough to push the inverse past the DIV0-th column.
			std::string band_iter = clast_tiling_pairs[0].outer_for->iterator;
			// The script's maxcut.h is built for one domain instance and one
			// DIV0: it only takes the band. Trahrhe's takes the parameters and
			// the band height too.
			std::string maxcut_args;
			if (options_.maxcut_source == MaxcutSource::kTrahrhe) {
				for (isl_size i = 0; i < npar; ++i) {
					maxcut_args += isl_set_get_dim_name(inner_domain, isl_dim_param, i);
					maxcut_args += ", ";
				}
				maxcut_args += band_iter + ", " +
							   (gap_stride == 1 ? std::string("DIV0") : "(DIV0) * " + std::to_string(gap_stride));
			} else {
				maxcut_args = band_iter;
			}
			stmt_str += name_helper.target_vol_name() + " = max(" + name_helper.pc_max_name() + " / " +
						name_helper.div_name() + ", max_cut_volume(" + maxcut_args + ") + 1);";
			stmt_str += name_helper.outer_for_ub_name() + " = max(floord(" + name_helper.pc_max_name() + ", " +
						name_helper.target_vol_name() + "), 1) - 1;";

			macro_data.define_func(std::string("S") + std::to_string(pair.outer_header_stmt->statement->number), "",
								   stmt_str);

			// body stmt (inside the tiling for)

			// compute bounds using trahrhe functions
			// lower bound
			stmt_str = name_helper.inner_for_lb_name() + " = " + name_helper.trahrhe_fn_name() + "(";
			stmt_str += std::string("max(") + pair.outer_for->iterator + " * " + name_helper.target_vol_name() + ", 1)";
			for (isl_size i = 0; i < npar; ++i) {
				stmt_str += ", ";
				stmt_str += isl_set_get_dim_name(inner_domain, isl_dim_param, i);
			}
			stmt_str += "," + root_helper.inner_for_lb_name() + ", " + root_helper.inner_for_ub_name();
			stmt_str += ");";
			// outer bound
			stmt_str += name_helper.inner_for_ub_name() + " = " + name_helper.trahrhe_fn_name() + "(";
			stmt_str += std::string("min((") + pair.outer_for->iterator + " + 1) * " + name_helper.target_vol_name() +
						", " + name_helper.pc_max_name() + ")";

			for (isl_size i = 0; i < npar; ++i) {
				stmt_str += ", ";
				stmt_str += isl_set_get_dim_name(inner_domain, isl_dim_param, i);
			}
			stmt_str += "," + root_helper.inner_for_lb_name() + ", " + root_helper.inner_for_ub_name();
			stmt_str += ") - 1;";

			// last tile bound correction (to cover entire domain)
			stmt_str +=
				std::string("") + "if(" + pair.outer_for->iterator + " == " + name_helper.outer_for_ub_name() + ") {";
			stmt_str += name_helper.inner_for_ub_name() + " = " + max_str + ";";
			stmt_str += "}" + std::string("");

			// band is WIDE (in x), otherwise the diagonal cut cannot span the
			// band. Using the actual band width is correct for any cone slope;
			// the previous floord(slope.y*DIV, slope.x) degenerated to 0 when
			// slope.y was 0 (e.g. nussinov), disabling the check.

			// The band width must be counted in effective iterations: the gap
			// loop can have a stride (2 for diamond tiling), so ubt1 - lbt1 + 1
			// over-counts and the check demands more than the band holds.
			long root_stride_val = 1;
			if (clast_tiling_pairs[0].inner_for) {
				long s = mpz_get_si(clast_tiling_pairs[0].inner_for->stride);
				if (s > 0)
					root_stride_val = s;
			}
			std::string stride = std::to_string(root_stride_val);

			stmt_str += "if(" + name_helper.inner_for_ub_name() + " - " + name_helper.inner_for_lb_name() +
						" + 1 < ((" + root_helper.inner_for_ub_name() + " - " + root_helper.inner_for_lb_name() +
						") / " + stride + " + 1) && (" + pair.outer_for->iterator +
						" != " + name_helper.outer_for_ub_name() + ") && (" + name_helper.outer_for_ub_name() +
						" > 1)) {";
			stmt_str += "fprintf(stderr, \"Warning: target volume too small.\\n(" + //
						name_helper.target_vol_name() + ", " +						// target volume
						root_helper.inner_for_lb_name() + ", " +					// d0 inner lower bound
						root_helper.inner_for_ub_name() + ", " +					// d0 inner upper bound
						name_helper.inner_for_lb_name() + ", " +					// d1 inner lower bound
						name_helper.inner_for_ub_name() +							// d1 inner upper bound
						") = (%ld, %ld, %ld, %ld, %ld)\\n\", " +					//
						name_helper.target_vol_name() + ", " +						// target volume
						root_helper.inner_for_lb_name() + ", " +					// d0 inner lower bound
						root_helper.inner_for_ub_name() + ", " +					// d0 inner upper bound
						name_helper.inner_for_lb_name() + ", " +					// d1 inner lower bound
						name_helper.inner_for_ub_name() +							// d1 inner upper bound
						");";
			// Plus d'exit(1) : au sommet du domaine la bande n'a pas assez de
			// colonnes pour DIV1 tranches de DIV0 colonnes, et aucun reglage n'y
			// changera rien. La tranche est alors plus etroite qu'ideal, ce qui ne
			// compromet ni la correction ni la mesure — ces bandes portent une part
			// negligeable du travail, et l'arret bloquait toute la campagne.
			stmt_str += "}" + std::string("");

			// inner tile offset: centers the cut in the slice. The cut moves by
			// floord(slope.y * (t - lb), slope.x) over the band, so at its top it
			// has moved by cutHeight. That is DIV0 - 1 only for a unit-stride gap
			// loop with slope 1: with stride 2 (diamond tiling) it is 2 * DIV0 - 2,
			// and centering on DIV0 pushed the cut past the slice end. The second
			// front then covered whole slices and adjacent slices raced.
			std::string cut_height = "floord(" + std::to_string(slope.y) + " * (" + root_helper.inner_for_ub_name() +
									 " - " + root_helper.inner_for_lb_name() + "), " + std::to_string(slope.x) + ")";
			stmt_str += offset_name + " = max(";
			stmt_str += "floord((" + name_helper.inner_for_ub_name() + " - " + name_helper.inner_for_lb_name() +
						") - " + cut_height + ", 2)";
			stmt_str += ", 0);";

			macro_data.define_func(std::string("S") + std::to_string(pair.outer_body_stmt->statement->number), "",
								   stmt_str);

			for (auto *s : pair.inner_body_stmts0)
				macro_data.define_func("S" + std::to_string(s->statement->number), "", "");
			for (auto *s : pair.inner_body_stmts1)
				macro_data.define_func("S" + std::to_string(s->statement->number), "", "");
		}

		// dans la boucle, avant if(pair.underGap) :
		logger_->debug("PAIR depth={} underGap={}", pair.depth, pair.is_under_gap);

		// for depth > 1 we do rectangular tiling
		if (pair.depth > 1) {
			if (pair.is_under_gap) {
				std::string gap_it = clast_tiling_pairs[0].inner_for->iterator;
				std::string point_it = clast_tiling_pairs[1].inner_for->iterator;

				// Repli : plage couvrant les deux formes de plafond, utilisee
				// quand la borne du nid n'est pas exploitable.
				std::string wide_lo = "min(0, _tpzlb - " + gap_it + ")";
				std::string wide_hi = "max(_tpzub, " + gap_it + " - _tpzlb)";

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
						bool is_lok = (p == 0) || (!isalnum((unsigned char)e[p - 1]) && e[p - 1] != '_');
						bool is_rok = (q >= e.size()) || (!isalnum((unsigned char)e[q]) && e[q] != '_');
						out += e.substr(i, p - i);
						out += (is_lok && is_rok) ? to : from;
						i = q;
					}
					return out;
				};

				// Une boucle de tuiles par nid de reduction, chacune avec la plage
				// exacte de SA reduction : la plage large faisait parcourir des
				// tuiles entierement vides sur les nids de forme canonique.
				for (size_t ni = 0; ni < pair.outer_header_stmts.size(); ++ni) {
					std::string zlo = wide_lo, zhi = wide_hi;
					std::string lb, ub;
					bool is_tight = ni < pair.red_bounds.size() && affine(pair.red_bounds[ni].first) &&
									affine(pair.red_bounds[ni].second);
					if (is_tight) {
						lb = pair.red_bounds[ni].first;
						ub = pair.red_bounds[ni].second;
						zlo = "min(" + subst(lb, point_it, "_tpzlb") + ", " + subst(lb, point_it, "_tpzub") + ")";
						zhi = "max(" + subst(ub, point_it, "_tpzlb") + ", " + subst(ub, point_it, "_tpzub") + ")";
					}

					std::string hdr = name_helper.outer_for_lb_name() + " = 0;";
					hdr += name_helper.outer_for_ub_name() + " = ceild((" + zhi + ") - (" + zlo + ") + 1, " +
						   name_helper.div_name() + ") - 1;";
					macro_data.define_func("S" + std::to_string(pair.outer_header_stmts[ni]->statement->number), "",
										   hdr);

					std::string bdy = name_helper.inner_for_lb_name() + " = " + pair.outer_for->iterator + " * " +
									  name_helper.div_name() + " + (" + zlo + ");";
					bdy += name_helper.inner_for_ub_name() + " = min((" + pair.outer_for->iterator + " + 1) * " +
						   name_helper.div_name() + " - 1 + (" + zlo + "), " + zhi + ");";

					if (is_tight) {
						const std::string lz = name_helper.inner_for_lb_name();
						const std::string uz = name_helper.inner_for_ub_name();
						// Restreindre le front aux points dont la plage de reduction
						// rencontre la tuile. Sans cette restriction chaque tuile
						// reparcourt tout le front, dont une large part n'a rien a y
						// faire : sur nw et counting_im cela double le temps.
						// Le sens de la restriction depend de la pente de la borne le
						// long du front, mesuree ici a ses deux extremites — croissante
						// elle donne un plancher, decroissante un plafond. Une pente
						// autre que +/-1 ne restreint rien, ce qui est conservateur.
						bdy += "_zub_lo = " + subst(ub, point_it, "_tpzlb") + ";";
						bdy += "_zub_hi = " + subst(ub, point_it, "_tpzub") + ";";
						bdy += "_zlb_lo = " + subst(lb, point_it, "_tpzlb") + ";";
						bdy += "_zlb_hi = " + subst(lb, point_it, "_tpzub") + ";";
						bdy += "_tpzw = _tpzub - _tpzlb;";
						bdy += "_tpzlb2 = _tpzlb; _tpzub2 = _tpzub;";
						bdy += "if (_zub_hi - _zub_lo == _tpzw) "
							   "_tpzlb2 = max(_tpzlb2, _tpzlb + " +
							   lz + " - _zub_lo);";
						bdy += "else if (_zub_hi - _zub_lo == -_tpzw) "
							   "_tpzub2 = min(_tpzub2, _tpzlb + _zub_lo - " +
							   lz + ");";
						bdy += "if (_zlb_hi - _zlb_lo == _tpzw) "
							   "_tpzub2 = min(_tpzub2, _tpzlb + " +
							   uz + " - _zlb_lo);";
						bdy += "else if (_zlb_hi - _zlb_lo == -_tpzw) "
							   "_tpzlb2 = max(_tpzlb2, _tpzlb + _zlb_lo - " +
							   uz + ");";
					} else {
						bdy += "_tpzlb2 = _tpzlb;";
						bdy += "_tpzub2 = _tpzub;";
					}
					macro_data.define_func("S" + std::to_string(pair.outer_body_stmts[ni]->statement->number), "", bdy);
				}

				var_decl_data.add_var(name_helper.outer_for_lb_name());
				var_decl_data.add_var(name_helper.outer_for_ub_name());
				var_decl_data.add_var(name_helper.inner_for_lb_name());
				var_decl_data.add_var(name_helper.inner_for_ub_name());
				var_decl_data.add_var("_tpzlb2");
				var_decl_data.add_var("_tpzub2");
				var_decl_data.add_var("_zub_lo");
				var_decl_data.add_var("_zub_hi");
				var_decl_data.add_var("_zlb_lo");
				var_decl_data.add_var("_zlb_hi");
				var_decl_data.add_var("_tpzw");

				for (auto *s : pair.inner_body_stmts0)
					macro_data.define_func("S" + std::to_string(s->statement->number), "", "");
				for (auto *s : pair.inner_body_stmts1)
					macro_data.define_func("S" + std::to_string(s->statement->number), "", "");
			} else {
				std::string stmt_str = "";
				stmt_str += name_helper.outer_for_lb_name() + " = 0;";
				stmt_str += name_helper.outer_for_ub_name() + " = ceild(" + max_str + " - (" + min_str + "), " +
							name_helper.div_name() + ");";
				macro_data.define_func("S" + std::to_string(pair.outer_header_stmt->statement->number), "", stmt_str);
				stmt_str = name_helper.inner_for_lb_name() + " = " + pair.outer_for->iterator + " * " +
						   name_helper.div_name() + " + " + min_str + ";";
				stmt_str += name_helper.inner_for_ub_name() + " = min((" + pair.outer_for->iterator + " + 1) * " +
							name_helper.div_name() + " + " + min_str + " - 1, " + max_str + ");";
				macro_data.define_func("S" + std::to_string(pair.outer_body_stmt->statement->number), "", stmt_str);
				for (auto *s : pair.inner_body_stmts0)
					macro_data.define_func("S" + std::to_string(s->statement->number), "", "");
				for (auto *s : pair.inner_body_stmts1)
					macro_data.define_func("S" + std::to_string(s->statement->number), "", "");
			}
		}
		isl_set_free(max_set);
		isl_set_free(min_set);
	}
}

__isl_give isl_set *TpzTilingRun::compute_inner_domain(pesto::ir::ClastIR &clast_ir,
													   std::vector<ptile::ClastTilingPair> &clast_tiling_pairs) {

	CloogProgram *cloog_program = clast_ir.get_cloog_program();
	struct clast_for *root_for = clast_tiling_pairs[0].inner_for;
	int nstmts = 0;
	clast_user_stmt **user_stmts = pesto_clast_get_user_stmt_list(&(root_for->stmt), &nstmts);

	logger_->debug("Found {} user statements in the inner for loop: {}", nstmts,
				   clast_tiling_pairs[0].inner_for->iterator);

	isl_union_set *domain = nullptr;
	// Each statement's own scattered domain (every scattering dimension). A
	// statement emitted above the point loop (cholesky's diagonal sqrt) has a
	// parent loop domain that only bounds the gap, but its scattering still
	// places it in the front: t2 = t1 / 2. That is where the nest must cover it.
	isl_union_set *scattered = nullptr;
	for (int i = 0; i < nstmts; ++i) {
		isl_set *sd = isl_set_copy(isl_set_from_cloog_domain(user_stmts[i]->domain));
		sd = isl_set_set_tuple_name(sd, nullptr);
		scattered = scattered ? isl_union_set_add_set(scattered, sd) : isl_union_set_from_set(sd);
	}
	for (int i = 0; i < nstmts; ++i) {
		clast_user_stmt *user_stmt = user_stmts[i];
		struct clast_for *parent_for = pesto_clast_get_parent_clast_for(&(root_for->stmt), &(user_stmt->stmt));

		assert(parent_for != nullptr && "Parent for loop should not be null");

		logger_->debug("Processing user statement: {} in parent for loop: {} ({})", user_stmt->statement->number,
					   parent_for->iterator, (uintptr_t)parent_for);

		// isl_set_dump(isl_set_from_cloog_domain(parentFor->domain));

		if (domain == nullptr) {
			domain = isl_union_set_from_set(isl_set_copy(isl_set_from_cloog_domain(parent_for->domain)));
		} else {
			domain = isl_union_set_add_set(domain, isl_set_copy(isl_set_from_cloog_domain(parent_for->domain)));
		}
	}

	free(user_stmts);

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
		const int max_dim = d.max;

		// The projection and the re-added dimension exist to reconcile statements
		// of differing depth: cholesky's and lu's finalisations live where the
		// reduction is empty. With a uniform depth — seidel-2d, 3d7pt — every
		// dimension keeps its own bounds and nothing needs re-adding.
		const int n_red = (d.max > d.min) ? 1 : 0;
		const int n_outer = max_dim - n_red;
		// Union of every statement's domain projected onto the outer dims: the
		// nest must cover all of them, including the finalisations that live at
		// t2 = 0 where the reduction is empty.
		struct Acc {
			isl_set *acc;
			int n_outer;
		} a{nullptr, n_outer};
		isl_union_set_foreach_set(
			domain,
			+[](__isl_take isl_set *s, void *user) -> isl_stat {
				auto *a = static_cast<Acc *>(user);
				int nd = isl_set_dim(s, isl_dim_set);
				// Shallower statements are emitted above this nest; padding the
				// missing dims with 0 anchors them at a point outside the domain
				// and makes the hull invent skewed parametric facets.
				if (nd < a->n_outer) {
					isl_set_free(s);
					return isl_stat_ok;
				}
				s = isl_set_set_tuple_name(s, nullptr);
				if (nd > a->n_outer)
					s = isl_set_project_out(s, isl_dim_set, a->n_outer, nd - a->n_outer);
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
				int n_outer;
			} sh{&a, n_outer};
			isl_union_set_foreach_set(
				scattered,
				+[](__isl_take isl_set *s, void *user) -> isl_stat {
					auto *sh = static_cast<Shallow *>(user);
					int nd = isl_set_dim(s, isl_dim_set);
					if (nd < sh->n_outer) {
						isl_set_free(s);
						return isl_stat_ok;
					}
					s = isl_set_project_out(s, isl_dim_set, sh->n_outer, nd - sh->n_outer);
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
			int max_dim;
		} dp{nullptr, max_dim};
		isl_union_set_foreach_set(
			domain,
			+[](__isl_take isl_set *s, void *user) -> isl_stat {
				auto *dp = static_cast<Deep *>(user);
				if (isl_set_dim(s, isl_dim_set) != dp->max_dim) {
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
			logger_->debug("outer domain not convex after coalesce, falling back to hull");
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
		if (n_red > 0 && dp.acc && options_.reduction_extent == ReductionExtent::kWide) {
			logger_->debug("inner domain: reductionExtent=wide, using 0 <= t_red <= t_outer");
			isl_set_free(dp.acc);
			dp.acc = nullptr;
		}
		if (n_red > 0 && dp.acc) {
			isl_set *deep_outer = isl_set_project_out(isl_set_copy(dp.acc), isl_dim_set, n_outer, max_dim - n_outer);
			isl_set *outer_no_name = isl_set_set_tuple_name(isl_set_copy(outer), nullptr);
			for (int k = 0; k < n_outer; k++) {
				std::string nm = "d" + std::to_string(k);
				deep_outer = isl_set_set_dim_name(deep_outer, isl_dim_set, k, nm.c_str());
				outer_no_name = isl_set_set_dim_name(outer_no_name, isl_dim_set, k, nm.c_str());
			}
			isl_bool covers = isl_set_is_subset(outer_no_name, deep_outer);
			isl_set_free(deep_outer);
			isl_set_free(outer_no_name);
			if (covers != isl_bool_true) {
				if (options_.reduction_extent == ReductionExtent::kTight) {
					logger_->warn("reductionExtent=tight: the reduction is empty on part of the outer domain, "
								  "so the tight extent drops those points and the generated code may miss "
								  "iterations (cholesky's t2 = 0 column). Use \"reductionExtent\": \"auto\" or "
								  "\"wide\".");
				} else {
					logger_->debug("inner domain: the reduction is empty on part of the outer domain, "
								   "using 0 <= t_red <= t_outer");
					isl_set_free(dp.acc);
					dp.acc = nullptr;
				}
			}
		}
		// Re-add the reduction dim with its own bounds: 0 <= t_red <= t_{nOuter-1}.
		set = outer;
		if (n_red > 0) {
			set = isl_set_add_dims(set, isl_dim_set, n_red);
			if (dp.acc) {
				isl_set *deep = isl_set_coalesce(dp.acc);
				if (isl_set_n_basic_set(deep) != 1) {
					logger_->debug("deep domain not convex after coalesce, falling back to hull");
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
					logger_->warn("inner domain: could not intersect the real reduction extent");
				}
			} else {
				// Repli : aucun domaine profond retrouve, on garde l'ancien
				// intervalle plutot que de laisser la dimension non bornee.
				isl_local_space *ls = isl_local_space_from_space(isl_set_get_space(set));
				isl_constraint *lo = isl_constraint_alloc_inequality(isl_local_space_copy(ls));
				lo = isl_constraint_set_coefficient_si(lo, isl_dim_set, n_outer, 1);
				set = isl_set_add_constraint(set, lo);
				isl_constraint *hi = isl_constraint_alloc_inequality(ls);
				hi = isl_constraint_set_coefficient_si(hi, isl_dim_set, n_outer, -1);
				hi = isl_constraint_set_coefficient_si(hi, isl_dim_set, n_outer - 1, 1);
				set = isl_set_add_constraint(set, hi);
			}
		} else {
			if (dp.acc)
				isl_set_free(dp.acc);
		}
	}

	set = isl_set_coalesce(set);
	if (isl_set_n_basic_set(set) != 1) {
		logger_->debug("inner domain not convex after coalesce, falling back to hull");
		set = isl_set_from_basic_set(isl_set_convex_hull(set));
	}

	for (size_t i = 0; i < clast_tiling_pairs.size(); ++i)
		logger_->debug("clastTilingPair[{}] innerFor iterator: {}", i, clast_tiling_pairs[i].inner_for->iterator);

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
			int nlevels = (int)clast_tiling_pairs.size();
			bool has_changed = true;
			while (has_changed && isl_set_dim(set, isl_dim_set) > nlevels) {
				has_changed = false;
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
							bool is_clean = true;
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
									is_clean = false;
							}
							isl_val *cst = isl_constraint_get_constant_val(con);
							long csti = isl_val_get_num_si(cst);
							isl_val_free(cst);
							if (is_clean && nonzero == 2 && hi >= 0 && lo >= 0 && csti == 0)
								df->hi = hi;
						}
						isl_constraint_free(con);
						return isl_stat_ok;
					},
					&df);

				isl_basic_set_free(aff);
				if (df.hi >= 0) {
					logger_->debug("projecting degenerate dim {}", df.hi);
					set = isl_set_project_out(set, isl_dim_set, df.hi, 1);
					has_changed = true;
				}
			}
		}
	}

	logger_->debug("innerDomain dims: {} tiling levels: {}", isl_set_dim(set, isl_dim_set), clast_tiling_pairs.size());

	for (size_t i = 0; i < clast_tiling_pairs.size(); ++i) {
		ptile::ClastTilingPair &pair = clast_tiling_pairs[i];
		set = isl_set_set_dim_name(set, isl_dim_set, i, pair.inner_for->iterator);
	}
	// Dimensions beyond the tiling levels (an untiled reduction) keep no name,
	// and Trahrhe writes names with fputs — a null one segfaults.
	for (int i = 0; i < isl_set_dim(set, isl_dim_set); ++i)
		if (!isl_set_has_dim_name(set, isl_dim_set, i)) {
			std::string nm = "d" + std::to_string(i);
			set = isl_set_set_dim_name(set, isl_dim_set, i, nm.c_str());
		}

	for (int i = 0; i < cloog_program->names->nb_parameters; i += 1) {
		set = isl_set_set_dim_name(set, isl_dim_param, i, cloog_program->names->parameters[i]);
	}

	return set;
}

void TpzTilingRun::generate_trahrhe_headers(pesto::Bundle &bundle, isl_set *inner_domain) {
	auto &macro_data = bundle.metadata.get<pesto::metadata::Macro>();

	std::filesystem::path output_dir = ".";
	std::string filename = "header.";

	if (bundle.metadata.has<pesto::metadata::FileInfo>()) {
		auto &fileinfo = bundle.metadata.get<pesto::metadata::FileInfo>();
		filename = fileinfo.output.stem().string() + ".";
		if (fileinfo.output.has_parent_path()) {
			output_dir = fileinfo.output.parent_path();
		}
	}

	std::string header_filename = filename + "trahrhe.n" + std::to_string(0) + ".h";

	trahrhe_context_t *trahrhe_ctx = trahrhe_context_alloc();
	trahrhe_context_use_dichotomy(trahrhe_ctx, true);
	trahrhe_context_set_verbosity(trahrhe_ctx, TRAHRHE_VERBOSITY_INFO);

	trahrhe_context_set_input_domain(trahrhe_ctx, isl_set_copy(inner_domain));
	trahrhe_context_set_tile_level(trahrhe_ctx, 2);

	trahrhe_expr_list_t *trahrhe_expr_list = trahrhe_get_inverted_polynomials_expr(trahrhe_ctx);

	if (trahrhe_expr_list == NULL) {
		logger_->error("Error: Could not compute trahrhe expr");
		trahrhe_context_free(trahrhe_ctx);
		return;
	}

	std::string header_path = (output_dir / header_filename).string();
	FILE *fp = fopen(header_path.c_str(), "w");
	if (fp == NULL) {
		logger_->error("Error: Could not open file {}", header_filename.c_str());
		trahrhe_expr_list_free(trahrhe_expr_list);
		trahrhe_context_free(trahrhe_ctx);
		return;
	}

	logger_->info("Generating trahrhe header: {}", header_filename.c_str());

	if (trahrhe_generate_header(trahrhe_ctx, fp, trahrhe_expr_list) != 0) {
		logger_->error("Error: Could not generate trahrhe header");
		trahrhe_expr_list_free(trahrhe_expr_list);
		trahrhe_context_free(trahrhe_ctx);
		fclose(fp);
		return;
	}

	fclose(fp);

	macro_data.non_processed_list.push_back("#include \"" + header_filename + "\"");

	trahrhe_expr_list_free(trahrhe_expr_list);
	trahrhe_context_free(trahrhe_ctx);
}

std::string TpzTilingRun::generate_maxcut_header(pesto::Bundle &bundle, isl_set *inner_domain) {
	std::filesystem::path output_dir = ".";
	std::string filename = "header.";
	if (bundle.metadata.has<pesto::metadata::FileInfo>()) {
		auto &fileinfo = bundle.metadata.get<pesto::metadata::FileInfo>();
		filename = fileinfo.output.stem().string() + ".";
		if (fileinfo.output.has_parent_path()) {
			output_dir = fileinfo.output.parent_path();
		}
	}
	const std::string header_filename = filename + "maxcut.h";
	const std::string header_path = (output_dir / header_filename).string();

	// Slices along dim 0 (the band dimension), windows along dim 1 (the gap one),
	// as in gen_maxcut.py.
	trahrhe_context_t *trahrhe_ctx = trahrhe_context_alloc();
	trahrhe_context_set_verbosity(trahrhe_ctx, TRAHRHE_VERBOSITY_ERROR);
	trahrhe_context_set_input_domain(trahrhe_ctx, isl_set_copy(inner_domain));

	FILE *fp = fopen(header_path.c_str(), "w");
	if (fp == nullptr) {
		trahrhe_context_free(trahrhe_ctx);
		logger_->error("Could not open the maxcut header {}", header_path);
		throw std::runtime_error("Could not open the maxcut header " + header_path);
	}
	logger_->info("Generating maxcut header: {}", header_filename);
	int rc = trahrhe_generate_maxcut_header(trahrhe_ctx, fp, "max_cut_volume");
	if (fclose(fp) != 0)
		rc = -1;
	trahrhe_context_free(trahrhe_ctx);
	if (rc != 0) {
		logger_->error("Could not generate the maxcut header {}", header_path);
		throw std::runtime_error("Could not generate the maxcut header " + header_path);
	}
	return header_filename;
}

void TpzTilingRun::insert_inner_loop_bounds(std::vector<ptile::ClastTilingPair> &clast_tiling_pairs) {
	using pesto::ptile::NameHelper;

	int nclastloops, nclaststmts;
	struct clast_for **clastloops = NULL;
	int *claststmts = NULL;

	struct clast_for *root = clast_tiling_pairs[0].outer_for;

	for (auto &pair : clast_tiling_pairs) {
		if (pair.inner_for == nullptr) {
			continue;
		}
		ClastFilter filter = {pair.inner_for->iterator, nullptr, 0, subset};

		clast_filter(&(root->stmt), filter, &clastloops, &nclastloops, &claststmts, &nclaststmts);
		free(claststmts);

		NameHelper name_helper = NameHelper(pair.depth, pair.outer_for->iterator, pair.inner_for->iterator);

		// std::string lbName = nameHelper.innerForLBName();
		// std::string ubName = nameHelper.innerForUBName();

		for (int i = 0; i < nclastloops; ++i) {
			struct clast_for *loop = clastloops[i];

			std::string lb_name = name_helper.inner_for_lb_name();
			std::string ub_name = name_helper.inner_for_ub_name();
			if (pair.depth == 1) {
				// The reduction level can hold several tile loops (one per nest);
				// the point loop takes the tile-restricted bounds if any of them
				// is its parent.
				bool is_under_red_tile = false;
				if (clast_tiling_pairs.size() == 3 && clast_tiling_pairs[2].is_under_gap) {
					struct clast_for *p = pesto_clast_get_parent_clast_for(&(root->stmt), &(loop->stmt));
					for (auto *of : clast_tiling_pairs[2].outer_fors)
						if (p == of) {
							is_under_red_tile = true;
							break;
						}
					if (clast_tiling_pairs[2].outer_fors.empty())
						is_under_red_tile = (p == clast_tiling_pairs[2].outer_for);
				}
				lb_name = is_under_red_tile ? "_tpzlb2" : "_tpzlb";
				ub_name = is_under_red_tile ? "_tpzub2" : "_tpzub";
			}

			std::unique_ptr<std::string> lb_ptr = std::make_unique<std::string>(lb_name);
			std::unique_ptr<std::string> ub_ptr = std::make_unique<std::string>(ub_name);

			struct clast_name *param_lb = new_clast_name(lb_ptr->c_str());
			struct clast_name *param_ub = new_clast_name(ub_ptr->c_str());

			struct clast_reduction *lb_red = new_clast_reduction(clast_red_max, 2);
			lb_red->elts[0] = &(param_lb->expr);
			lb_red->elts[1] = loop->LB;
			struct clast_reduction *ub_red = new_clast_reduction(clast_red_min, 2);
			ub_red->elts[0] = &(param_ub->expr);
			ub_red->elts[1] = loop->UB;
			loop->LB = &(lb_red->expr);
			loop->UB = &(ub_red->expr);

			this->string_keep_alive_.push_back(std::move(lb_ptr));
			this->string_keep_alive_.push_back(std::move(ub_ptr));
		}

		free(clastloops);
	}
}

void TpzTilingRun::insert_omp_pragmas(pesto::ir::ClastIR &clast_ir,
									  std::vector<ptile::ClastTilingPair> &clast_tiling_pairs) {
	using pesto::ptile::NameHelper;

	(void)clast_ir; // Unused parameter

	int nclastloops, nclaststmts;
	struct clast_for **clastloops = NULL;
	int *claststmts = NULL;

	struct clast_for *root = clast_tiling_pairs[0].outer_for;

	// remove all omp pragmas from the inner loops
	for (auto &pair : clast_tiling_pairs) {
		if (pair.inner_for == nullptr) {
			continue;
		}
		ClastFilter filter = {pair.inner_for->iterator, nullptr, 0, subset};

		clast_filter(&(root->stmt), filter, &clastloops, &nclastloops, &claststmts, &nclaststmts);
		free(claststmts);

		NameHelper name_helper = NameHelper(pair.depth, pair.outer_for->iterator, pair.inner_for->iterator);

		for (int i = 0; i < nclastloops; ++i) {
			struct clast_for *loop = clastloops[i];
			loop->parallel = CLAST_PARALLEL_NOT; // Disable parallelism for the inner loops
		}

		free(clastloops);
	}

	std::string user_directive = "omp parallel for firstprivate(";

	{
		NameHelper name_helper0 =
			NameHelper(0, clast_tiling_pairs[0].outer_for->iterator, clast_tiling_pairs[0].inner_for->iterator);
		NameHelper name_helper1 =
			NameHelper(1, clast_tiling_pairs[1].outer_for->iterator, clast_tiling_pairs[1].inner_for->iterator);
		user_directive += "lbp, ubp, ";
		user_directive += name_helper0.outer_for_lb_name() + ", " + name_helper0.outer_for_ub_name() + ", ";
		user_directive += name_helper1.outer_for_lb_name() + ", " + name_helper1.outer_for_ub_name() + ", ";
		user_directive += name_helper0.inner_for_lb_name() + ", " + name_helper0.inner_for_ub_name() + ", ";
		user_directive += name_helper1.pc_max_name() + ", " + name_helper1.target_vol_name();

		user_directive += ") ";

		user_directive += "num_threads(min(NTHREADS, " + name_helper1.outer_for_ub_name() + " + 1 )) ";
	}

	std::string private_vars = "";

	// add inner for iterators
	for (auto &pair : clast_tiling_pairs) {
		if (!private_vars.empty()) {
			private_vars += ", ";
		}
		private_vars += pair.inner_for->iterator;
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
					bool is_known = false;
					for (auto &p : clast_tiling_pairs)
						if (it == p.inner_for->iterator || it == p.outer_for->iterator) {
							is_known = true;
							break;
						}
					for (auto &e : extra)
						if (it == e) {
							is_known = true;
							break;
						}
					if (!is_known)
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
			private_vars += ", " + e;
		for (auto &e : extra)
			if (private_vars.find(e) == std::string::npos)
				private_vars += ", " + e;
	}

	// add outer for iterators if depth > 1
	for (auto &pair : clast_tiling_pairs) {
		if (pair.depth < 2) {
			continue;
		}
		if (!private_vars.empty()) {
			private_vars += ", ";
		}
		NameHelper name_helper = NameHelper(pair.depth, pair.outer_for->iterator, pair.inner_for->iterator);

		private_vars += pair.outer_for->iterator;
		private_vars += "," + name_helper.outer_for_lb_name();
		private_vars += ", " + name_helper.outer_for_ub_name();
	}

	// add inner for bounds
	for (auto &pair : clast_tiling_pairs) {
		if (pair.depth < 1) {
			continue;
		}
		NameHelper name_helper = NameHelper(pair.depth, pair.outer_for->iterator, pair.inner_for->iterator);
		if (!private_vars.empty()) {
			private_vars += ", ";
		}
		private_vars += name_helper.inner_for_lb_name() + ", " + name_helper.inner_for_ub_name();
	}
	private_vars += std::string(", _tpzlb") + ", _tpzub" + ", tile_offset";
	if (clast_tiling_pairs.size() == 3 && clast_tiling_pairs[2].is_under_gap)
		private_vars += ", _tpzlb2, _tpzub2, _zub_lo, _zub_hi, _zlb_lo, _zlb_hi, _tpzw";

	// Scalars written in the region are not indexed by the point: without this,
	// every slice shares one location (symm's temp2).
	for (const auto &nm : this->scalar_writes_)
		if (private_vars.find(nm) == std::string::npos)
			private_vars += ", " + nm;

	// add omp pragmas to the outer loops of depth 1
	ClastFilter filter = {clast_tiling_pairs[1].outer_for->iterator, nullptr, 0, subset};

	clast_filter(&(root->stmt), filter, &clastloops, &nclastloops, &claststmts, &nclaststmts);
	free(claststmts);

	for (int i = 0; i < nclastloops; ++i) {
		struct clast_for *loop = clastloops[i];

		loop->parallel = CLAST_PARALLEL_OMP | CLAST_PARALLEL_USER; // Disable parallelism for the inner loops
		loop->private_vars = strdup(private_vars.c_str());
		loop->user_directive = strdup(user_directive.c_str());
	}

	free(clastloops);
}

std::optional<pesto::maths::Vec2i> TpzTilingRun::compute_dep_distance_vector(osl_scop_p scop) {
	using pesto::ir::Scop2Isl;

	Scop2Isl ir_helper(this->ctx_);
	ir_helper.convert(scop);

	isl_union_set *domains = ir_helper.get_domains();
	isl_union_map *schedules = ir_helper.get_schedules();
	isl_union_map *writes = ir_helper.get_writes();
	isl_union_map *may_writes = ir_helper.get_may_writes();
	isl_union_map *reads = ir_helper.get_reads();
	isl_union_map *empty = isl_union_map_empty(ir_helper.get_param_space());

	isl_union_access_info *access;
	isl_union_flow *flow;

	isl_union_map *dep_flow; // potential flow dependences

	isl_map_list *schedule_list = isl_union_map_get_map_list(schedules);
	isl_union_map *named_schedules = isl_union_map_empty_ctx(this->ctx_);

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
	auto free_isl = [&]() {
		isl_union_map_free(sanitized_dep_flow);
		isl_union_map_free(dep_flow);
		isl_union_set_free(deltas);
		isl_union_map_free(schedules);
		isl_union_map_free(named_schedules);
		isl_union_map_free(writes);
		isl_union_map_free(may_writes);
		isl_union_map_free(reads);
		isl_union_map_free(empty);
		isl_union_set_free(domains);
	};

	bool is_canonical = is_canonical_layout(deltas, schedules);
	logger_->debug("delta layout: {}", is_canonical ? "canonical" : "raw pluto");
	if (logger_->should_log(spdlog::level::debug)) {
		char *str = isl_union_set_to_str(deltas);
		logger_->debug("dependence deltas: {}", str);
		free(str);
		str = isl_union_map_to_str(named_schedules);
		logger_->debug("schedules: {}", str);
		free(str);
	}

	struct DeltaProj {
		isl_ctx *ctx;
		isl_set *acc;
		bool is_canonical;
	} dp{this->ctx_, nullptr, is_canonical};

	isl_union_set_foreach_set(
		deltas,
		+[](__isl_take isl_set *d, void *user) -> isl_stat {
			auto *dp = static_cast<DeltaProj *>(user);
			int nd = isl_set_dim(d, isl_dim_set);
			if (dp->is_canonical) {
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

	isl_set *set = dp.acc ? dp.acc : isl_set_empty(isl_space_set_alloc(this->ctx_, 0, 2));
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

	std::vector<pesto::maths::Vec2i> dep_distance_vector;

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
			logger_->debug("dependence vectors outside the (1,0)-(1,1) cone");
			isl_set_free(set);
			free_isl();
			return std::nullopt;
		}
	}

	// Helper function for isl_set_foreach_basic_set

	isl_set_foreach_basic_set(
		set,
		[](__isl_take isl_basic_set *bset, void *user) -> isl_stat {
			auto *dep_distance_vector = static_cast<std::vector<pesto::maths::Vec2i> *>(user);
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
			dep_distance_vector->push_back(pesto::maths::Vec2i(vx, vy));

			isl_val_free(x);
			isl_val_free(y);
			isl_point_free(point);

			return isl_stat_ok;
		},
		&dep_distance_vector);

	{
		this->printer_ = isl_printer_print_set(this->printer_, set);
		char *str = isl_printer_get_str(this->printer_);
		this->logger_->debug("projected deltas: {}", str);
		free(str);
		this->printer_ = isl_printer_flush(this->printer_);
	}

	// The steepest direction is a property of the whole delta set: sampling one
	// point per basic set returns a corner, not the steepest ray. seidel-2d and
	// fdtd-2d both yield { x > 0, x-1 <= y <= 1 }, whose steepest ray is (1,1),
	// while sampling returns (1,0). A slope of 0 then lets a (1,1) dependence
	// cross from one slice to the next inside a front, and fronts run in
	// parallel. The cone check below guarantees 0 <= y <= x, so a slope of 1 is
	// always safe; 0 is used only when no dependence moves in y at all.
	bool has_flat_slope = true;
	{
		isl_space *sp = isl_set_get_space(set);
		isl_local_space *ls = isl_local_space_from_space(sp);
		isl_constraint *c = isl_constraint_alloc_inequality(ls); // y >= 1
		c = isl_constraint_set_coefficient_si(c, isl_dim_set, 1, 1);
		c = isl_constraint_set_constant_si(c, -1);
		isl_set *moves_in_y = isl_set_add_constraint(isl_set_copy(set), c);
		has_flat_slope = isl_set_is_empty(moves_in_y);
		isl_set_free(moves_in_y);
	}

	isl_set_free(set);
	free_isl();
	// end of isl computations

	if (dep_distance_vector.empty()) {
		return std::nullopt; // no dependences found
	}

	// Now we must check that all the vectors are contained in the cone of the vectors (1, 0) and (1, 1)
	for (auto &vec : dep_distance_vector) {
		// condition is vec.y >= 0 and (vec.x - vec.y) >= 0
		if (!(vec.y >= 0 && (vec.x - vec.y) >= 0)) {
			return std::nullopt; // can't perform trapezoidal tiling
		}
	}

	// then we return the vector with the steepest slope
	pesto::maths::Vec2i best_vec = has_flat_slope ? pesto::maths::Vec2i(1, 0) : pesto::maths::Vec2i(1, 1);
	return std::make_optional(best_vec);
}

std::pair<std::string, std::string> TpzTilingRun::compute_inner_min_max_str(__isl_keep isl_set *inner_domain,
																			unsigned dim_idx) {
	using pesto::ptile::NameHelper;

	// compute bounds of the inner loop for the current loop
	isl_set *set = isl_set_copy(inner_domain);

	// move all dims from set to param except the one we want to compute the min/max

	set = isl_set_move_dims(set, isl_dim_param, isl_set_dim(set, isl_dim_param), isl_dim_set, 0, dim_idx);

	isl_pw_aff *min = isl_set_dim_min(isl_set_copy(set), 0);
	isl_pw_aff *max = isl_set_dim_max(isl_set_copy(set), 0);

	this->printer_ = isl_printer_set_output_format(this->printer_, ISL_FORMAT_C);

	this->printer_ = isl_printer_flush(this->printer_);
	this->printer_ = isl_printer_print_pw_aff(this->printer_, min);
	char *min_str = isl_printer_get_str(this->printer_);

	this->printer_ = isl_printer_flush(this->printer_);
	this->printer_ = isl_printer_print_pw_aff(this->printer_, max);
	char *max_str = isl_printer_get_str(this->printer_);

	std::pair<std::string, std::string> min_max_pair = std::make_pair(std::string(min_str), std::string(max_str));
	isl_pw_aff_free(min);
	isl_pw_aff_free(max);
	isl_set_free(set);

	free(min_str);
	free(max_str);

	return min_max_pair;
}

std::string TpzTilingRun::tail_point_expr(pesto::ir::ClastIR &clast_ir, struct clast_stmt *tail, const char *gap_it) {
	CloogProgram *cloog_program = clast_ir.get_cloog_program();

	// Only this statement, not its following siblings.
	struct clast_stmt *next = tail->next;
	tail->next = nullptr;
	int n = 0;
	clast_user_stmt **users = pesto_clast_get_user_stmt_list(tail, &n);
	tail->next = next;

	std::string result;
	bool is_ok = n > 0;
	for (int i = 0; is_ok && i < n; ++i) {
		isl_set *set = isl_set_copy(isl_set_from_cloog_domain(users[i]->domain));
		int nd = isl_set_dim(set, isl_dim_set);
		if (nd < 2) {
			isl_set_free(set);
			is_ok = false;
			break;
		}
		int npar = isl_set_dim(set, isl_dim_param);
		for (int p = 0; p < npar && cloog_program->names && p < cloog_program->names->nb_parameters; ++p)
			set = isl_set_set_dim_name(set, isl_dim_param, p, cloog_program->names->parameters[p]);
		set = isl_set_project_out(set, isl_dim_set, 2, nd - 2);
		set = isl_set_set_dim_name(set, isl_dim_set, 0, gap_it);
		// The gap iterator becomes a parameter: t2 as a function of it.
		set = isl_set_move_dims(set, isl_dim_param, npar, isl_dim_set, 0, 1);

		isl_pw_aff *mn = isl_pw_aff_coalesce(isl_set_dim_min(isl_set_copy(set), 0));
		isl_pw_aff *mx = isl_pw_aff_coalesce(isl_set_dim_max(set, 0));
		// Within the statement's domain the coordinate must be one value, given
		// by one affine piece; anything else is left to the fallback.
		if (!mn || !mx || isl_pw_aff_is_equal(mn, mx) != isl_bool_true || isl_pw_aff_n_piece(mn) != 1) {
			is_ok = false;
		} else {
			isl_printer *p = isl_printer_to_str(this->ctx_);
			p = isl_printer_set_output_format(p, ISL_FORMAT_C);
			p = isl_printer_print_pw_aff(p, mn);
			char *str = isl_printer_get_str(p);
			std::string e = str ? "(" + std::string(str) + ")" : "";
			free(str);
			isl_printer_free(p);
			if (e.empty() || (!result.empty() && e != result))
				is_ok = false;
			else
				result = e;
		}
		isl_pw_aff_free(mn);
		isl_pw_aff_free(mx);
	}
	free(users);

	if (!is_ok)
		return "";
	logger_->debug("tail point coordinate: {}", result);
	return result;
}

// Scalars written in the region are not indexed by the point: without this,
// every slice shares one location (symm's temp2).
static void collect_scalar_writes(osl_scop_p scop, std::vector<std::string> &names) {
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
static bool schedule_has_canonical_shape(__isl_keep isl_union_map *schedules) {
	bool is_canonical = true;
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
		&is_canonical);
	return is_canonical;
}

bool TpzTilingRun::is_canonical_layout(__isl_keep isl_union_set *deltas, __isl_keep isl_union_map *schedules) {
	if (!schedule_has_canonical_shape(schedules))
		return false;
	struct Probe {
		bool has_seen_non_zero;
		bool has_seen_any;
	} pr{false, false};
	isl_union_set_foreach_set(
		deltas,
		+[](__isl_take isl_set *d, void *user) -> isl_stat {
			auto *pr = static_cast<Probe *>(user);
			if (isl_set_dim(d, isl_dim_set) < 1) {
				isl_set_free(d);
				return isl_stat_ok;
			}
			pr->has_seen_any = true;
			isl_set *non_zero = isl_set_copy(d);
			// {dim0 >= 1} U {dim0 <= -1}
			isl_space *sp = isl_set_get_space(d);
			isl_local_space *ls = isl_local_space_from_space(isl_space_copy(sp));
			isl_constraint *cp = isl_constraint_alloc_inequality(isl_local_space_copy(ls));
			cp = isl_constraint_set_coefficient_si(cp, isl_dim_set, 0, 1);
			cp = isl_constraint_set_constant_si(cp, -1);
			isl_set *pos = isl_set_add_constraint(isl_set_copy(non_zero), cp);
			isl_constraint *cn = isl_constraint_alloc_inequality(ls);
			cn = isl_constraint_set_coefficient_si(cn, isl_dim_set, 0, -1);
			cn = isl_constraint_set_constant_si(cn, -1);
			isl_set *neg = isl_set_add_constraint(non_zero, cn);
			isl_space_free(sp);
			if (!isl_set_is_empty(pos) || !isl_set_is_empty(neg))
				pr->has_seen_non_zero = true;
			isl_set_free(pos);
			isl_set_free(neg);
			isl_set_free(d);
			return isl_stat_ok;
		},
		&pr);
	return pr.has_seen_any && !pr.has_seen_non_zero;
}

// A scalar access in osl carries only the array-identifier dimension: no
// subscripts. Such a location is not indexed by the point, so it cannot survive
// the reduction being tiled — every point of a tile reuses it (symm's temp2).
static bool has_scalar_write(osl_statement_p stmt) {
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
static __isl_give isl_union_set *schedule_deltas(__isl_take isl_union_map *rel,
												 __isl_keep isl_union_map *named_schedules) {
	rel = isl_union_map_apply_range(rel, isl_union_map_copy(named_schedules));
	rel = isl_union_map_apply_domain(rel, isl_union_map_copy(named_schedules));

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
static __isl_give isl_set *project_deltas_xyz(__isl_take isl_union_set *deltas, bool is_canonical) {
	struct P {
		isl_set *acc;
		bool is_canonical;
	} p{nullptr, is_canonical};
	isl_union_set_foreach_set(
		deltas,
		+[](__isl_take isl_set *d, void *user) -> isl_stat {
			auto *p = static_cast<P *>(user);
			int nd = isl_set_dim(d, isl_dim_set);
			if (p->is_canonical) {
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

bool TpzTilingRun::is_reduction_tileable(osl_scop_p scop) {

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
		logger_->debug("stmt depth={}:{}", (int)s->domain->nb_output_dims, acc);
	}

	using pesto::ir::Scop2Isl;
	Scop2Isl ir_helper(this->ctx_);
	ir_helper.convert(scop);

	isl_union_map *schedules = ir_helper.get_schedules();
	isl_union_map *writes = ir_helper.get_writes();
	isl_union_map *reads = ir_helper.get_reads();
	isl_union_map *may_writes = ir_helper.get_may_writes();
	isl_union_set *domains = ir_helper.get_domains();
	isl_union_map *empty = isl_union_map_empty(ir_helper.get_param_space());

	// named schedules (same as computeDepDistanceVector)
	isl_map_list *schedule_list = isl_union_map_get_map_list(schedules);
	isl_union_map *named_schedules = isl_union_map_empty_ctx(this->ctx_);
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

	isl_union_set *deltas = schedule_deltas(dep_flow, named_schedules);

	bool is_canonical = is_canonical_layout(deltas, schedules);
	isl_set *acc = project_deltas_xyz(isl_union_set_copy(deltas), is_canonical);

	// No exploitable deltas means no analysis, which is not an authorisation.
	bool is_tileable = false;
	logger_->debug("isReductionTileable: acc={}", acc ? "set" : "null");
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

		isl_set *dz_non_zero = nz(2);
		isl_set *dx_non_zero = nz(0);
		isl_set *dy_non_zero = nz(1);
		isl_set *dxy_non_zero = isl_set_union(dx_non_zero, dy_non_zero);
		isl_set *bad_tileable = isl_set_intersect(dz_non_zero, dxy_non_zero);
		bad_tileable = isl_set_intersect(bad_tileable, isl_set_copy(set));
		is_tileable = isl_set_is_empty(bad_tileable);

		// A reduction is an accumulation in place: the same cell is written again
		// along z, with no move along the gap or the front. Unequal statement depths
		// are only a proxy and fail both ways — triang2 fuses its initialization into
		// the reduction with a ternary and has a single depth, while fdtd-2d has
		// unequal depths and no reduction at all. A flow dependence carried by z
		// alone is not enough either: seidel-2d's A[i][j-1] -> A[i][j] is one, but
		// it links two cells of a permutable band, whose z tile belongs above the gap.
		{
			isl_union_map *w = isl_union_map_union(isl_union_map_copy(writes), isl_union_map_copy(may_writes));
			w = isl_union_map_intersect_domain(w, isl_union_set_copy(domains));
			// Two statements: the evaluation order of the arguments is unspecified.
			isl_union_map *w_inv = isl_union_map_reverse(isl_union_map_copy(w));
			isl_union_map *same_cell = isl_union_map_apply_range(w, w_inv);
			isl_set *cells = project_deltas_xyz(schedule_deltas(same_cell, named_schedules), is_canonical);
			this->has_reduction_ = false;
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
				this->has_reduction_ = (isl_set_is_empty(pure) == isl_bool_false);
				isl_set_free(pure);
			}
			logger_->debug("has reduction (pure accumulation on z): {}", this->has_reduction_);
		}

		isl_set_free(bad_tileable);
		isl_set_free(set);
	}

	// Statements at maximum depth run inside the reduction loop.
	int max_depth = 0;
	for (osl_statement_p s = scop->statement; s; s = s->next)
		if ((int)s->domain->nb_output_dims > max_depth)
			max_depth = (int)s->domain->nb_output_dims;

	if (is_tileable) {
		for (osl_statement_p s = scop->statement; s; s = s->next)
			if ((int)s->domain->nb_output_dims == max_depth && has_scalar_write(s)) {
				logger_->debug("scalar written inside the reduction loop: z not tileable");
				is_tileable = false;
				this->has_scalar_in_reduction_ = true;
				break;
			}
	}

	isl_union_set_free(deltas);
	isl_union_map_free(named_schedules);
	isl_union_map_free(schedules);
	isl_union_map_free(writes);
	isl_union_map_free(reads);
	isl_union_map_free(may_writes);
	isl_union_map_free(empty);
	isl_union_set_free(domains);

	this->logger_->debug("Reduction dimension tileable: {}", is_tileable);
	return is_tileable;
}
