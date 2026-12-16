/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <isl/ctx.h>
#include <isl/flow.h>
#include <isl/id.h>
#include <isl/map.h>
#include <isl/printer.h>
#include <isl/set.h>
#include <isl/space.h>
#include <isl/union_map.h>
#include <isl/union_set.h>

#include <cloog/cloog.h>

#include <osl/scop.h>

#include <pluto/osl_pluto.h>
#include <pluto/pluto.h>
#include <pluto/pluto_internal.h>
#include <pluto/program.h>

#include <pesto/Bundle.hpp>
#include <pesto/PlutoWrapper.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/ir/Scop2Isl.hpp>
#include <pesto/metadata/VarDecl.hpp>
#include <pesto/pass/PlutoPass.hpp>
#include <pesto/support/isl.h>

namespace {
// Turns on Pluto's own debug output (to stdout), for debugging pesto.
constexpr bool kIsPlutoDebugOn = false;

// Puts an int back to its value when the scope ends, exception or not.
class RestoreOnExit {
  public:
	explicit RestoreOnExit(int &value) : value_(value), saved_(value) {}
	~RestoreOnExit() {
		value_ = saved_;
	}
	RestoreOnExit(const RestoreOnExit &) = delete;
	RestoreOnExit &operator=(const RestoreOnExit &) = delete;

  private:
	int &value_;
	int saved_;
};
} // namespace

using namespace pesto::pass;

namespace {

struct DimCollector {
	/* per statement: the ORDERED list of its original iterator names */
	std::map<std::string, std::vector<std::string>> names;
};

isl_stat collect_dim(__isl_take isl_set *set, void *user) {
	auto *c = static_cast<DimCollector *>(user);
	const char *tuple = isl_set_get_tuple_name(set);
	if (tuple != nullptr) {
		std::vector<std::string> dims;
		unsigned n = isl_set_dim(set, isl_dim_set);
		for (unsigned d = 0; d < n; d++) {
			const char *dn = isl_set_get_dim_name(set, isl_dim_set, d);
			dims.push_back(dn ? dn : "");
		}
		c->names[tuple] = std::move(dims);
	}
	isl_set_free(set);
	return isl_stat_ok;
}

struct ProjBuilder {
	const std::map<std::string, std::vector<std::string>> *orig_names;
	isl_union_map *proj;
	bool is_ok = true;
};

/* pi : S_i[post-pluto dims] -> S_i[original dims], matched BY NAME.
 * Pluto inserts its tile iterators (zT*) at the position of the tiled loop,
 * not at the end — so we cannot project by position. */
isl_stat build_proj(__isl_take isl_set *new_set, void *user) {
	auto *b = static_cast<ProjBuilder *>(user);
	const char *tuple = isl_set_get_tuple_name(new_set);
	if (tuple == nullptr) {
		isl_set_free(new_set);
		return isl_stat_ok;
	}
	auto it = b->orig_names->find(tuple);
	if (it == b->orig_names->end()) {
		spdlog::warn("legality check: statement '{}' has no pre-pluto counterpart", tuple);
		b->is_ok = false;
		isl_set_free(new_set);
		return isl_stat_ok;
	}
	const std::vector<std::string> &want = it->second;
	std::set<std::string> want_set(want.begin(), want.end());

	isl_map *pi = isl_set_identity(isl_set_copy(new_set)); /* S_i[new] -> S_i[new] */

	/* drop every output dim that is not an original iterator; iterate backwards
	 * so the surviving indices stay valid */
	int n_new = isl_map_dim(pi, isl_dim_out);
	for (int d = n_new - 1; d >= 0; --d) {
		const char *dn = isl_map_get_dim_name(pi, isl_dim_out, d);
		if (dn == nullptr || want_set.count(dn) == 0) {
			pi = isl_map_project_out(pi, isl_dim_out, d, 1);
		}
	}

	if ((size_t)isl_map_dim(pi, isl_dim_out) != want.size()) {
		spdlog::warn("legality check: '{}' kept {} of {} original iterators", tuple, isl_map_dim(pi, isl_dim_out),
					 want.size());
		b->is_ok = false;
	}

	pi = isl_map_set_tuple_name(pi, isl_dim_out, tuple);
	b->proj = isl_union_map_add_map(b->proj, pi);
	isl_set_free(new_set);
	return isl_stat_ok;
}

} // namespace

PlutoPass::PlutoPass() : PlutoPass(Options()) {}

PlutoPass::PlutoPass(Options options) : IPass("pluto"), options_(options) {
	this->pluto_.silent(!kIsPlutoDebugOn)
		.quiet(!kIsPlutoDebugOn)
		.debug(kIsPlutoDebugOn)
		.more_debug(kIsPlutoDebugOn)
		.identity(false)
		.isl_dep(true)
		.tile(false)
		.diamond_tile(false)
		.parallel(false)
		.prevector(false)
		.unroll_jam(false);
}

PlutoPass::~PlutoPass() {
	// nothing to do
}

static __isl_give isl_union_map *compute_deps(isl_ctx *ctx, osl_scop_p scop) {
	pesto::ir::Scop2Isl conv(ctx);
	conv.convert(scop);

	isl_union_map *sched = conv.get_schedules();
	isl_union_map *reads = conv.get_reads();
	isl_union_map *writes = isl_union_map_union(conv.get_writes(), conv.get_may_writes());

	/* pairs of accesses hitting the same array element, at least one a write */
	isl_union_map *wr =
		isl_union_map_apply_range(isl_union_map_copy(writes), isl_union_map_reverse(isl_union_map_copy(reads)));
	isl_union_map *rw =
		isl_union_map_apply_range(isl_union_map_copy(reads), isl_union_map_reverse(isl_union_map_copy(writes)));
	isl_union_map *ww =
		isl_union_map_apply_range(isl_union_map_copy(writes), isl_union_map_reverse(isl_union_map_copy(writes)));

	isl_union_map *conflict = isl_union_map_union(wr, isl_union_map_union(rw, ww));

	/* keep only the pairs ordered by the ORIGINAL schedule */
	isl_union_map *before = isl_union_map_lex_lt_union_map(isl_union_map_copy(sched), isl_union_map_copy(sched));
	isl_union_map *deps = isl_union_map_intersect(conflict, before);
	deps = isl_union_map_coalesce(deps);

	isl_union_map_free(sched);
	isl_union_map_free(reads);
	isl_union_map_free(writes);
	return deps;
}

/** Post-pluto schedule, re-expressed on the ORIGINAL (pre-pluto) statement
 *  domains: { D_orig -> Scat }. Returns nullptr if the projection fails. */
static __isl_give isl_union_map *projected_schedule(spdlog::logger &logger, isl_ctx *ctx, osl_scop_p scop,
													__isl_keep isl_union_set *orig_domains, bool *reliable) {
	*reliable = true;

	pesto::ir::Scop2Isl conv(ctx);
	conv.convert(scop);

	isl_union_set *new_domains = conv.get_domains();
	isl_union_map *sched = conv.get_schedules();

	DimCollector c;
	isl_union_set_foreach_set(orig_domains, &collect_dim, &c);

	ProjBuilder b{&c.names, isl_union_map_empty(isl_union_set_get_space(new_domains)), true};
	isl_union_set_foreach_set(new_domains, &build_proj, &b);
	if (!b.is_ok) {
		*reliable = false;
	}

	isl_union_map *sched_proj = isl_union_map_apply_domain(isl_union_map_copy(sched), b.proj);

	isl_union_set *covered = isl_union_map_domain(isl_union_map_copy(sched_proj));
	if (isl_union_set_is_equal(covered, orig_domains) != isl_bool_true) {
		logger.warn("legality check: projected schedule does not cover all original domains");
		*reliable = false;
	}
	isl_union_set_free(covered);

	isl_union_map_free(sched);
	isl_union_set_free(new_domains);
	return sched_proj;
}

static __isl_give isl_union_map *violated_deps(spdlog::logger &logger, isl_ctx *ctx, osl_scop_p scop,
											   __isl_keep isl_union_map *deps, __isl_keep isl_union_set *orig_domains,
											   bool *reliable) {
	isl_union_map *sched_proj = projected_schedule(logger, ctx, scop, orig_domains, reliable);

	isl_union_map *before =
		isl_union_map_lex_lt_union_map(isl_union_map_copy(sched_proj), isl_union_map_copy(sched_proj));
	isl_union_map *violated = isl_union_map_subtract(isl_union_map_copy(deps), before);
	violated = isl_union_map_coalesce(violated);

	isl_union_map_free(sched_proj);
	return violated;
}

/** Outermost scattering dimension that is a real loop AND carries no dependence.
 *  Returns -1 if there is none. Scattering dims are 0-based; the CLooG iterator
 *  for dim d is "t<d+1>". */
static int find_parallel_dim(spdlog::logger &logger, isl_ctx *ctx, osl_scop_p scop, __isl_keep isl_union_map *deps,
							 __isl_keep isl_union_set *orig_domains) {
	bool is_reliable = false;
	isl_union_map *sched_proj = projected_schedule(logger, ctx, scop, orig_domains, &is_reliable);
	if (!is_reliable) {
		logger.warn("parallelism detection: unreliable schedule projection, giving up");
		isl_union_map_free(sched_proj);
		return -1;
	}

	/* Dependences in the SCATTERING space. schedProj maps original iterations to
	 * scattering points, so this is exact for the pairs — but the RANGE must come
	 * from the post-pluto schedule, whose tile dims (zT) are not projected out. */
	isl_union_map *sdeps = isl_union_map_apply_domain(isl_union_map_copy(deps), isl_union_map_copy(sched_proj));
	sdeps = isl_union_map_apply_range(sdeps, isl_union_map_copy(sched_proj));
	sdeps = isl_union_map_coalesce(sdeps);

	/* range of the PROJECTED schedule: expressed over the original iterators,
	 * where a scalar dim like pluto's "0/42" really is a single point.
	 * fullSched keeps the zT tile iterators, and isl cannot see that the dim
	 * collapses — it reports an interval, and the scalar test fails. */
	isl_union_set *range_set = isl_union_map_range(isl_union_map_copy(sched_proj));
	isl_set *range = isl_set_from_union_set(range_set);
	int ndim = isl_set_dim(range, isl_dim_set);

	isl_map *deps_map = (isl_union_map_n_map(sdeps) > 0) ? isl_map_from_union_map(isl_union_map_copy(sdeps)) : nullptr;

	int found = -1;

	if (deps_map != nullptr) {
		isl_printer *p = isl_printer_to_str(ctx);
		p = isl_printer_set_output_format(p, ISL_FORMAT_ISL);
		p = isl_printer_print_map(p, deps_map);
		char *s = isl_printer_get_str(p);
		logger.debug("scattering deps:\n{}", s);
		free(s);
		isl_printer_free(p);
	}

	for (int d = 0; d < ndim && found < 0; d++) {
		/* (a) real loop? A dim is a loop only if some statement iterates over it.
		 * Testing the range of all statements together is wrong: a sequence dim
		 * (durbin: 0 for the statements before the loop, 1 for the loop body) has
		 * several values overall but one per statement. It was taken for a loop,
		 * no dependence is carried "at" it, and the whole scop was run in parallel. */
		struct LoopProbe {
			int d;
			bool is_loop;
		} lp{d, false};
		isl_union_map_foreach_map(
			sched_proj,
			+[](__isl_take isl_map *m, void *user) -> isl_stat {
				auto *lp = static_cast<LoopProbe *>(user);
				isl_set *r = isl_map_range(m);
				int n = isl_set_dim(r, isl_dim_set);
				if (lp->d < n) {
					if (lp->d + 1 < n) {
						r = isl_set_project_out(r, isl_dim_set, lp->d + 1, n - lp->d - 1);
					}
					if (lp->d > 0) {
						r = isl_set_project_out(r, isl_dim_set, 0, lp->d);
					}
					if (isl_set_is_singleton(r) == isl_bool_false) {
						lp->is_loop = true;
					}
				}
				isl_set_free(r);
				return isl_stat_ok;
			},
			&lp);
		if (!lp.is_loop) {
			logger.debug("  dim {} (t{}): scalar, skipped", d, d + 1);
			continue;
		}

		/* (b) carried at d? */
		bool is_parallel = true;
		if (deps_map != nullptr) {
			isl_map *carried = isl_map_copy(deps_map);
			for (int e = 0; e < d; e++) {
				carried = isl_map_equate(carried, isl_dim_in, e, isl_dim_out, e);
			}
			carried = isl_map_order_lt(carried, isl_dim_in, d, isl_dim_out, d);

			is_parallel = (isl_map_is_empty(carried) == isl_bool_true);
			isl_map_free(carried);
		}

		logger.debug("  dim {} (t{}): loop, {}", d, d + 1, is_parallel ? "PARALLEL" : "carries dependences");
		if (is_parallel) {
			found = d;
		}
	}

	if (deps_map != nullptr) {
		isl_map_free(deps_map);
	}
	isl_set_free(range);
	// isl_union_map_free(fullSched);
	isl_union_map_free(sdeps);
	isl_union_map_free(sched_proj);
	return found;
}

std::set<std::string_view> PlutoPass::input_irs() const {
	return {pesto::ir::OpenScopIR::kId};
}
std::optional<std::string_view> PlutoPass::output_ir() const {
	return pesto::ir::OpenScopIR::kId;
}

pesto::Bundle PlutoPass::apply(pesto::Bundle &&bundle) {
	ir::OpenScopIR *scop_ir = bundle.ir_as<pesto::ir::OpenScopIR>();
	osl_scop_p c_scop = scop_ir->scop();

	if (osl_generic_lookup(c_scop->extension, OSL_URI_LOOP) != nullptr) {
		osl_generic_remove(&c_scop->extension, OSL_URI_LOOP);
	}
	if (osl_generic_lookup(c_scop->extension, OSL_URI_PLUTO_UNROLL) != nullptr) {
		osl_generic_remove(&c_scop->extension, OSL_URI_PLUTO_UNROLL);
	}

	/* ---- snapshot BEFORE pluto: the original schedule is still in the scop ---- */
	isl_ctx *ctx = isl_ctx_alloc();
	isl_union_map *deps = nullptr;
	isl_union_set *orig_domains = nullptr;
	if (options_.should_check_legality) {
		{
			pesto::ir::Scop2Isl conv(ctx);
			conv.convert(c_scop);
			orig_domains = conv.get_domains();
		}
		deps = compute_deps(ctx, c_scop);
	}

	// --quiet (info logging off) wins over the pipeline's "silent": false, for this run only.
	{
		PlutoOptions &pluto_options = this->pluto_.get_options();
		RestoreOnExit restore_silent(pluto_options.silent);
		RestoreOnExit restore_quiet(pluto_options.quiet);
		if (!logger_->should_log(spdlog::level::info)) {
			pluto_options.silent = 1;
			pluto_options.quiet = 1;
		}
		this->pluto_.run(c_scop);
	}

	osl_loop_p ll = (osl_loop_p)osl_generic_lookup(c_scop->extension, OSL_URI_LOOP);
	if (ll == nullptr) {
		logger_->info("pluto: no loop extension — no parallel loop was recorded");
	} else {
		for (osl_loop_p l = ll; l != NULL; l = l->next) {
			logger_->info("pluto: loop iter='{}' directive={} nb_stmts={}", l->iter, l->directive, l->nb_stmts);
		}
	}

	/* ---- verify AFTER pluto ---- */
	if (deps != nullptr) {
		bool is_reliable = false;
		isl_union_map *violated = violated_deps(*logger_, ctx, c_scop, deps, orig_domains, &is_reliable);
		bool is_illegal = (isl_union_map_is_empty(violated) == isl_bool_false);

		std::string report;
		if (is_illegal) {
			isl_printer *p = isl_printer_to_str(ctx);
			p = isl_printer_set_output_format(p, ISL_FORMAT_ISL);
			p = isl_printer_print_union_map(p, violated);
			char *str = isl_printer_get_str(p);
			report = str ? str : "<unprintable>";
			free(str);
			isl_printer_free(p);
		}

		int pd = find_parallel_dim(*logger_, ctx, c_scop, deps, orig_domains);
		osl_loop_p ll = (osl_loop_p)osl_generic_lookup(c_scop->extension, OSL_URI_LOOP);

		if (pd >= 0) {
			std::string iter = "t" + std::to_string(pd + 1);
			if (ll != nullptr) {
				if (iter != std::string(ll->iter)) {
					// A scop can hold several bands with different parallel
					// dimensions; this analysis is global and cannot arbitrate
					// per entry. Leave the names alone — pesto_clast_annotate_loops
					// matches by name and falls back on the statement ids.
					logger_->debug("pluto named '{}' parallel, global analysis says '{}'; keeping pluto's", ll->iter,
								   iter);
				}
			} else {
				logger_->info("pluto found no parallel loop; '{}' is parallel — build an osl_loop entry", iter);
				osl_loop_p nl = osl_loop_malloc();
				nl->iter = strdup(iter.c_str());
				// Every statement deep enough to carry that dimension.
				int n = 0, num = 0;
				for (osl_statement_p s = c_scop->statement; s; s = s->next)
					if ((int)s->scattering->nb_output_dims > pd)
						n++;
				nl->nb_stmts = n;
				nl->stmt_ids = (int *)malloc((n ? n : 1) * sizeof(int));
				int idx = 0;
				for (osl_statement_p s = c_scop->statement; s; s = s->next) {
					num++;
					if ((int)s->scattering->nb_output_dims > pd)
						nl->stmt_ids[idx++] = num;
				}
				nl->directive = CLAST_PARALLEL_OMP;
				nl->private_vars = strdup("");
				osl_generic_add(&c_scop->extension, osl_generic_shell(nl, osl_loop_interface()));
			}
		} else if (ll != nullptr) {
			logger_->warn("pluto named '{}' parallel, but no dim is; dropping the extension", ll->iter);
			osl_generic_remove(&c_scop->extension, OSL_URI_LOOP);
		}

		/* free EVERYTHING before any throw: the ctx must outlive no isl object */
		isl_union_map_free(violated);
		isl_union_map_free(deps);
		isl_union_set_free(orig_domains);

		if (!is_reliable) {
			logger_->error("legality check could not run (schedule/domain mismatch). "
						   "This is a bug in the checker, NOT a Pluto bug — the schedule was not verified.");
			throw std::runtime_error("pesto: legality check failed to run");
		}
		if (is_illegal) {
			logger_->error("Pluto produced an ILLEGAL schedule. Violated dependences:\n{}", report);
			throw std::runtime_error("pluto: illegal schedule");
		}
		logger_->info("Schedule legality check passed");
	}
	isl_ctx_free(ctx);

	/* ---- unchanged: scatnames -> varDecl ---- */
	auto &var_decl = bundle.metadata.get<pesto::metadata::VarDecl>();
	osl_scatnames_p scatnames = (osl_scatnames_p)osl_generic_lookup(c_scop->extension, OSL_URI_SCATNAMES);
	if (scatnames != nullptr) {
		for (size_t i = 0; i < osl_strings_size(scatnames->names); i++) {
			var_decl.add_var(scatnames->names->string[i]);
		}
	}
	var_decl.add_var("lbp, ubp");
	var_decl.add_var("lbv, ubv");
	var_decl.add_var("lb, ub");

	return std::move(bundle);
}
