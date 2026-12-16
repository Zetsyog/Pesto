#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/ir/Scop2Isl.hpp>
#include <pesto/pass/SkewPass.hpp>

#include <isl/aff.h>
#include <isl/constraint.h>
#include <isl/flow.h>
#include <isl/local_space.h>
#include <isl/map.h>
#include <isl/printer.h>
#include <isl/set.h>
#include <isl/space.h>
#include <isl/union_map.h>
#include <isl/union_set.h>
#include <isl/val.h>

#include <osl/osl.h>

#include <algorithm>
#include <stdexcept>

using namespace pesto::pass;

SkewPass::SkewPass() : SkewPass(Options()) {}

SkewPass::SkewPass(Options options) : IPass("skew"), options_(std::move(options)) {
	if (!options_.transform.empty()) {
		transform_ = SkewTransform::parse(options_.transform);
		has_transform_ = true;
	}
}
SkewPass::~SkewPass() {}

std::set<std::string_view> SkewPass::input_irs() const {
	return {pesto::ir::OpenScopIR::kId};
}
std::optional<std::string_view> SkewPass::output_ir() const {
	return pesto::ir::OpenScopIR::kId;
}

namespace {

std::vector<std::string> statement_iterators(osl_statement_p stmt) {
	std::vector<std::string> iters;
	osl_body_p body = (osl_body_p)osl_generic_lookup(stmt->extension, OSL_URI_BODY);
	int nb = body ? osl_strings_size(body->iterators) : 0;
	for (int i = 0; i < nb; i++)
		iters.push_back(body->iterators->string[i]);
	return iters;
}

// "S2 (substitute[1])": how messages name the statement at index `idx`.
std::string statement_label(int idx) {
	return "S" + std::to_string(idx + 1) + " (substitute[" + std::to_string(idx) + "])";
}

// Constant value of scattering output dim `o` (a beta dim of a 2d+1
// scattering), or false when it depends on iterators or parameters.
bool scattering_constant(osl_relation_p scat, int o, long &value) {
	int prec = scat->precision;
	int out_base = 1;
	for (int r = 0; r < scat->nb_rows; r++) {
		long c = osl_int_get_si(prec, scat->m[r][out_base + o]);
		if (c == 0)
			continue;
		if (!osl_int_zero(prec, scat->m[r][0]))
			return false; // inequality
		for (int col = 1; col < scat->nb_columns - 1; col++)
			if (col != out_base + o && !osl_int_zero(prec, scat->m[r][col]))
				return false;
		long k = osl_int_get_si(prec, scat->m[r][scat->nb_columns - 1]);
		if (k % c != 0)
			return false;
		value = -k / c;
		return true;
	}
	return false;
}

// Make scattering output dim `o` the constant `value`.
bool set_scattering_constant(osl_relation_p scat, int o, long value) {
	int prec = scat->precision;
	for (int r = 0; r < scat->nb_rows; r++) {
		if (osl_int_zero(prec, scat->m[r][1 + o]))
			continue;
		for (int col = 1; col < scat->nb_columns - 1; col++)
			osl_int_set_si(prec, &scat->m[r][col], 0);
		osl_int_set_si(prec, &scat->m[r][1 + o], -1);
		osl_int_set_si(prec, &scat->m[r][scat->nb_columns - 1], value);
		return true;
	}
	return false;
}

bool is_in(const std::vector<std::string> &v, const std::string &x) {
	return std::find(v.begin(), v.end(), x) != v.end();
}

// The loop on `iter` directly inside the innermost loop of statement `stmtIdx`
// (identity scattering): the statements that share its enclosing loops and
// have `iter` as their next iterator.
struct SiblingLoop {
	std::vector<int> stmts; // the statements in that loop
	int depth = 0;			// the statement's depth n; the loop's beta is dim 2n
	long beta = 0;			// the loop's beta at dim 2n
	bool is_before = false; // the statement runs before the loop
	std::string error;		// why it was not found
};

SiblingLoop find_sibling_loop(osl_scop_p scop, int stmt_idx, const std::string &iter) {
	SiblingLoop loop;
	std::vector<osl_statement_p> stmts;
	for (osl_statement_p st = scop->statement; st; st = st->next)
		stmts.push_back(st);
	osl_statement_p s = stmts.at(stmt_idx);
	std::vector<std::string> s_iters = statement_iterators(s);
	int n = (int)s_iters.size();
	loop.depth = n;

	// Betas 0..n of S: the loops enclosing it and its place in the innermost one.
	std::vector<long> s_beta(n + 1);
	for (int b = 0; b <= n; b++)
		if (2 * b >= s->scattering->nb_output_dims || !scattering_constant(s->scattering, 2 * b, s_beta[b])) {
			loop.error = "its scattering is not an identity (run Pluto with \"identity\": true first)";
			return loop;
		}

	bool is_deeper = false;
	for (int k = 0; k < (int)stmts.size(); k++) {
		if (k == stmt_idx)
			continue;
		std::vector<std::string> t_iters = statement_iterators(stmts[k]);
		if ((int)t_iters.size() <= n || !std::equal(s_iters.begin(), s_iters.end(), t_iters.begin()))
			continue;
		bool is_same_loops = true;
		long tb = 0;
		for (int b = 0; b <= n && is_same_loops; b++) {
			is_same_loops = 2 * b < stmts[k]->scattering->nb_output_dims &&
							scattering_constant(stmts[k]->scattering, 2 * b, tb) && (b == n || tb == s_beta[b]);
		}
		if (!is_same_loops)
			continue;
		if (t_iters[n] != iter) {
			is_deeper = is_deeper || is_in(t_iters, iter);
			continue;
		}
		if (!loop.stmts.empty() && tb != loop.beta) {
			loop.error = "several sibling loops iterate on it";
			return loop;
		}
		loop.beta = tb;
		loop.stmts.push_back(k);
	}
	if (loop.stmts.empty()) {
		loop.error = is_deeper ? "its loop is not directly inside the statement's innermost loop"
							   : "no sibling loop iterates on it";
		return loop;
	}
	loop.is_before = s_beta[n] < loop.beta;
	return loop;
}

} // namespace

static osl_relation_p skew_statement_scattering(spdlog::logger &logger, const SkewTransform &transform,
												osl_statement_p stmt, const std::vector<std::string> &param_names,
												const SkewPass::Substitution &subs) {
	// original loop iterators, in domain order
	std::vector<std::string> domain_iters = statement_iterators(stmt);
	if (domain_iters.empty()) {
		logger.error("skew: statement has no named iterators");
		return nullptr;
	}

	// Work on a copy of the existing (identity) scattering, keeping its exact
	// osl layout. We only rewrite the rows of the loop dimensions.
	osl_relation_p scat = osl_relation_clone(stmt->scattering);
	int prec = scat->precision;

	int n_out = scat->nb_output_dims; // 7 for a 3-loop nest
	int n_in = scat->nb_input_dims;	  // = #iterators
	int n_param = scat->nb_parameters;

	// Column layout of an osl relation row:
	//   [0]           : equality flag (0 = equality)
	//   [1 .. nOut]   : output dims  o0..o_{nOut-1}
	//   [nOut+1 .. nOut+nIn] : input dims (iterators), in domain order
	//   [.. +nParam]  : parameters
	//   [last]        : constant
	int out_base = 1;
	int in_base = 1 + n_out;

	auto index_of = [](const std::vector<std::string> &names, const std::string &name) -> int {
		for (int d = 0; d < (int)names.size(); d++)
			if (names[d] == name)
				return d;
		return -1;
	};

	// The loop output dims are the odd positions (1,3,...); the k-th loop dim
	// takes the k-th target of the transform. A lower-dimensional statement (a
	// 2-D init in a 3-D nest) has scalar zeros in its remaining odd slots, not
	// loop dims, and a target on an iterator it lacks (z = k on i,j) leaves that
	// slot alone. With a substitution for the iterators it lacks, every target
	// is placed, so that it sits where the substituted value says (trisolv:
	// x[i] /= L[i][i] at j = i, after the j loop).
	int n_loop_dims = (int)domain_iters.size();
	int loop_idx = 0;
	for (int o = 1; o < n_out; o += 2, loop_idx++) {
		bool is_own_dim = loop_idx < n_loop_dims;
		if (loop_idx >= (int)transform.targets().size()) {
			if (is_own_dim) {
				logger.error("skew: more loop dims than transform targets");
				osl_relation_free(scat);
				return nullptr;
			}
			break;
		}
		SkewTarget t = SkewTransform::substitute(transform.targets().at(loop_idx), subs);
		if (!is_own_dim) {
			if (subs.empty())
				break; // remaining odd slots are scalars for this statement
			bool is_known = true;
			for (const auto &kv : t.coeffs)
				is_known = is_known && (index_of(domain_iters, kv.first) >= 0 || index_of(param_names, kv.first) >= 0);
			if (!is_known)
				continue; // e.g. z = k on a statement with neither k nor a value for it
		}

		// Find the row that defines this output dim o: it has a nonzero entry
		// in column (outBase + o). In the identity it is -1.
		int row = -1;
		for (int r = 0; r < scat->nb_rows; r++) {
			int v = osl_int_get_si(prec, scat->m[r][out_base + o]);
			if (v != 0) {
				row = r;
				break;
			}
		}
		if (row < 0) {
			logger.error("skew: could not find the row defining output dim {}", o);
			osl_relation_free(scat);
			return nullptr;
		}

		// Convention (from the identity): output coeff is -1, so the constraint
		// is  -o + <expr> = 0, i.e. o = <expr>. We therefore place the target
		// coefficients directly into the input and parameter columns.
		osl_int_set_si(prec, &scat->m[row][out_base + o], -1);
		for (int d = 0; d < n_in + n_param; d++)
			osl_int_set_si(prec, &scat->m[row][in_base + d], 0);
		for (const auto &kv : t.coeffs) {
			int idx = index_of(domain_iters, kv.first);
			if (idx < 0 && index_of(param_names, kv.first) >= 0 && index_of(param_names, kv.first) < n_param)
				idx = n_in + index_of(param_names, kv.first);
			if (idx < 0 || idx >= n_in + n_param) {
				logger.error("skew: iterator '{}' is not a loop iterator of this statement", kv.first);
				osl_relation_free(scat);
				return nullptr;
			}
			osl_int_set_si(prec, &scat->m[row][in_base + idx], kv.second);
		}
		// Constraint is  -o + <expr> + const = 0, i.e. o = <expr> + const.
		osl_int_set_si(prec, &scat->m[row][scat->nb_columns - 1], t.constant);
	}

	return scat;
}

static SkewTarget infer_substitution(isl_ctx *ctx, osl_scop_p scop, int stmt_idx, const std::string &iter) {
	std::vector<osl_statement_p> stmts;
	for (osl_statement_p st = scop->statement; st; st = st->next)
		stmts.push_back(st);
	osl_statement_p s = stmts.at(stmt_idx);
	std::vector<std::string> s_iters = statement_iterators(s);
	int n = (int)s_iters.size();
	auto fail = [&](const std::string &why) -> std::runtime_error {
		std::string msg = "skew: cannot infer a value for '" + iter + "' in statement " + statement_label(stmt_idx) +
						  ": " + why + "; give it with \"substitute\"";
		return std::runtime_error(msg);
	};

	SiblingLoop loop = find_sibling_loop(scop, stmt_idx, iter);
	if (!loop.error.empty())
		throw fail(loop.error);
	const std::vector<int> &in_loop = loop.stmts;
	bool is_before = loop.is_before;

	// { [outer iterators] -> [iter] } over the union of the loop's statements.
	using pesto::ir::Scop2Isl;
	Scop2Isl ir_helper(ctx);
	ir_helper.convert(scop);
	isl_union_set *domains = ir_helper.get_domains();
	isl_set *loop_dom = nullptr;
	for (int k : in_loop) {
		std::string name = "S_" + std::to_string(k);
		isl_set *d = nullptr;
		isl_set_list *list = isl_union_set_get_set_list(domains);
		for (int i = 0; i < isl_set_list_n_set(list) && !d; i++) {
			isl_set *cand = isl_set_list_get_set(list, i);
			if (name == isl_set_get_tuple_name(cand))
				d = cand;
			else
				isl_set_free(cand);
		}
		isl_set_list_free(list);
		if (!d)
			continue;
		int nd = isl_set_dim(d, isl_dim_set);
		d = isl_set_project_out(d, isl_dim_set, n + 1, nd - n - 1);
		d = isl_set_reset_tuple_id(d);
		loop_dom = loop_dom ? isl_set_union(loop_dom, d) : d;
	}
	isl_union_set_free(domains);
	if (!loop_dom)
		throw fail("its loop has no domain");

	isl_map *m = isl_map_from_range(loop_dom);
	m = isl_map_move_dims(m, isl_dim_in, 0, isl_dim_out, 0, n);
	isl_pw_multi_aff *pma = is_before ? isl_map_lexmin_pw_multi_aff(m) : isl_map_lexmax_pw_multi_aff(m);
	pma = isl_pw_multi_aff_coalesce(pma);

	struct Piece {
		int count = 0;
		isl_aff *aff = nullptr;
	} piece;
	isl_pw_multi_aff_foreach_piece(
		pma,
		+[](__isl_take isl_set *set, __isl_take isl_multi_aff *ma, void *user) -> isl_stat {
			auto *p = static_cast<Piece *>(user);
			if (p->count++ == 0)
				p->aff = isl_multi_aff_get_aff(ma, 0);
			isl_set_free(set);
			isl_multi_aff_free(ma);
			return isl_stat_ok;
		},
		&piece);
	isl_pw_multi_aff_free(pma);
	if (piece.count != 1) {
		isl_aff_free(piece.aff);
		throw fail(std::string("the ") + (is_before ? "first" : "last") +
				   " value of its loop is not one affine expression");
	}

	SkewTarget t;
	t.name = iter;
	bool integral = isl_aff_dim(piece.aff, isl_dim_div) == 0;
	auto take = [&](isl_val *v, const std::string &name) {
		if (!isl_val_is_int(v))
			integral = false;
		else if (!name.empty() && !isl_val_is_zero(v))
			t.coeffs[name] = (int)isl_val_get_num_si(v);
		else if (name.empty())
			t.constant = (int)isl_val_get_num_si(v);
		isl_val_free(v);
	};
	for (int d = 0; d < n; d++)
		take(isl_aff_get_coefficient_val(piece.aff, isl_dim_in, d), s_iters[d]);
	for (int p = 0; p < (int)isl_aff_dim(piece.aff, isl_dim_param); p++)
		take(isl_aff_get_coefficient_val(piece.aff, isl_dim_param, p),
			 isl_aff_get_dim_name(piece.aff, isl_dim_param, p));
	take(isl_aff_get_constant_val(piece.aff), "");
	isl_aff_free(piece.aff);
	if (!integral)
		throw fail("the bound of its loop is not an integer affine expression");
	if (!is_before)
		t.constant += 1; // the loop's exit value
	return t;
}

static void check_cone(spdlog::logger &logger, isl_ctx *ctx, osl_scop_p scop) {
	using pesto::ir::Scop2Isl;
	Scop2Isl ir_helper(ctx);
	ir_helper.convert(scop);

	isl_union_map *schedules = ir_helper.get_schedules();

	isl_union_map *reads = ir_helper.get_reads();
	isl_union_map *writes = ir_helper.get_writes();

	isl_union_access_info *access = isl_union_access_info_from_sink(isl_union_map_copy(reads));
	access = isl_union_access_info_set_must_source(access, isl_union_map_copy(writes));
	access = isl_union_access_info_set_schedule_map(access, isl_union_map_copy(schedules));
	isl_union_flow *flow = isl_union_access_info_compute_flow(access);
	isl_union_map *dep = isl_union_flow_get_must_dependence(flow);
	isl_union_flow_free(flow);

	// Map dependences through the schedule so deltas are computed in the SKEWED
	// scattering space, not the original (i,j,k) domain. Without this, the
	// deltas reflect the un-skewed geometry.
	dep = isl_union_map_apply_domain(dep, isl_union_map_copy(schedules));
	dep = isl_union_map_apply_range(dep, isl_union_map_copy(schedules));

	isl_union_set *deltas = isl_union_map_deltas(dep);

	struct Acc {
		isl_set *set;
	} acc{nullptr};
	// After mapping through the schedule, deltas live in the 7-dim scattering
	// space [0, x, 0, y, 0, z, 0]. The loop axes we want are dims 1 (x) and 3 (y).
	isl_union_set_foreach_set(
		deltas,
		+[](__isl_take isl_set *d, void *user) -> isl_stat {
			auto *a = static_cast<Acc *>(user);
			int nd = isl_set_dim(d, isl_dim_set);
			if (nd < 4) {
				isl_set_free(d);
				return isl_stat_ok;
			}
			d = isl_set_project_out(d, isl_dim_set, 4, nd - 4);
			d = isl_set_project_out(d, isl_dim_set, 2, 1);
			d = isl_set_project_out(d, isl_dim_set, 0, 1);
			d = isl_set_set_tuple_name(d, nullptr);
			a->set = a->set ? isl_set_union(a->set, d) : d;
			return isl_stat_ok;
		},
		&acc);

	isl_union_set_free(deltas);
	isl_union_map_free(schedules);
	isl_union_map_free(reads);
	isl_union_map_free(writes);

	if (!acc.set) {
		logger.warn("skew: no dependence vectors found; cannot verify the cone");
		return;
	}
	acc.set = isl_set_coalesce(acc.set);

	isl_space *sp = isl_set_get_space(acc.set);
	isl_set *cone = isl_set_universe(isl_space_copy(sp));
	isl_local_space *lls = isl_local_space_from_space(sp);
	isl_constraint *c1 = isl_constraint_alloc_inequality(isl_local_space_copy(lls));
	c1 = isl_constraint_set_coefficient_si(c1, isl_dim_set, 1, 1); // dy >= 0
	cone = isl_set_add_constraint(cone, c1);
	isl_constraint *c2 = isl_constraint_alloc_inequality(isl_local_space_copy(lls));
	c2 = isl_constraint_set_coefficient_si(c2, isl_dim_set, 0, 1); // dx - dy >= 0
	c2 = isl_constraint_set_coefficient_si(c2, isl_dim_set, 1, -1);
	cone = isl_set_add_constraint(cone, c2);
	isl_local_space_free(lls);

	isl_set *outside = isl_set_subtract(isl_set_copy(acc.set), cone);
	int empty = isl_set_is_empty(outside);
	if (!empty) {
		char *s = isl_set_to_str(outside);
		std::string msg = std::string("skew: 2-D cone check found vectors outside (1,0)-(1,1) "
									  "in the (x,y) projection: ") +
						  (s ? s : "?") +
						  " — this is expected for >2-D stencils (heat-3d); "
						  "trapezoidal legality is verified downstream in computeDepDistanceVector.";
		free(s);
		isl_set_free(outside);
		isl_set_free(acc.set);
		logger.warn("{}", msg);
		return; // ne bloque plus
	}
	isl_set_free(outside);
	isl_set_free(acc.set);
	logger.info("skew: all distance vectors lie in the (1,0)-(1,1) cone");
}

pesto::Bundle SkewPass::apply(pesto::Bundle &&bundle) {
	ir::OpenScopIR *scop_ir = bundle.ir_as<pesto::ir::OpenScopIR>();
	osl_scop_p scop = scop_ir->scop();

	// No explicit transform: recover the skewing Pluto already applied, from the
	// current scattering, and rewrite it in canonical [0,x,0,y,0,z,0] form — the
	// same path the DP kernels take.
	if (!has_transform_) {
		logger_->error("skew: no transform specified");
		throw std::runtime_error("skew: no transform specified");
	}

	// parameter names from the scop context
	std::vector<std::string> param_names;
	if (scop->parameters && scop->parameters->data) {
		osl_strings_p params = (osl_strings_p)scop->parameters->data;
		int np = osl_strings_size(params);
		for (int p = 0; p < np; p++)
			param_names.push_back(params->string[p]);
	}

	std::vector<osl_statement_p> stmts;
	for (osl_statement_p stmt = scop->statement; stmt; stmt = stmt->next)
		stmts.push_back(stmt);
	if (options_.substitutions && options_.substitutions->size() != stmts.size()) {
		std::string msg = "skew: 'substitute' has " + std::to_string(options_.substitutions->size()) +
						  " entries, but the scop has " + std::to_string(stmts.size()) +
						  " statements (one entry per statement, {} for none)";
		logger_->error("{}", msg);
		throw std::runtime_error(msg);
	}

	isl_ctx *ctx = isl_ctx_alloc();

	// Resolve every substitution before rewriting any scattering: inference
	// reads the identity scattering of the other statements.
	std::vector<Substitution> subs(stmts.size());
	bool was_inferred = false;
	try {
		for (int k = 0; k < (int)stmts.size(); k++) {
			std::vector<std::string> iters = statement_iterators(stmts[k]);
			if (options_.substitutions) {
				subs[k] = (*options_.substitutions)[k];
				for (const auto &[name, expr] : subs[k]) {
					if (is_in(iters, name))
						throw std::runtime_error("skew: statement " + statement_label(k) + " has an iterator '" + name +
												 "', it cannot be substituted");
					for (const auto &kv : expr.coeffs)
						if (!is_in(iters, kv.first) && !is_in(param_names, kv.first))
							throw std::runtime_error("skew: in the value of '" + name + "' for statement " +
													 statement_label(k) + ", '" + kv.first +
													 "' is neither one of its iterators nor a parameter");
				}
				continue;
			}
			// Only the iterators a leading target needs and the statement lacks:
			// this used to be an error, so configurations that worked are unchanged.
			int lead = std::min(iters.size(), transform_.targets().size());
			for (int l = 0; l < lead; l++) {
				for (const auto &kv : transform_.targets()[l].coeffs) {
					if (is_in(iters, kv.first) || is_in(param_names, kv.first) || subs[k].count(kv.first))
						continue;
					SkewTarget v = infer_substitution(ctx, scop, k, kv.first);
					logger_->warn("skew: statement {} has no iterator '{}'; inferred {} = {}", statement_label(k),
								  kv.first, kv.first, SkewTransform::expr_to_string(v));
					subs[k][kv.first] = v;
					was_inferred = true;
				}
			}
		}
	} catch (const std::exception &e) {
		logger_->error("{}", e.what());
		isl_ctx_free(ctx);
		throw;
	}
	if (was_inferred) {
		std::string arr = "[";
		for (size_t k = 0; k < subs.size(); k++) {
			arr += k ? ", {" : "{";
			bool is_first = true;
			for (const auto &[name, expr] : subs[k]) {
				arr += (is_first ? "\"" : ", \"") + name + "\": \"" + SkewTransform::expr_to_string(expr) + "\"";
				is_first = false;
			}
			arr += "}";
		}
		arr += "]";
		logger_->warn("skew: inferred values for missing iterators; set them explicitly with \"substitute\": {}", arr);
	}

	// A statement given a value for the iterator of a sibling loop now sits in
	// that loop's iterations: move it into the loop, ordered before or after the
	// loop's statements at the same point. Left as a sibling, CLooG would emit it
	// outside the loop, where trapezoidal tiling does not reach it.
	struct Move {
		int stmt;
		SiblingLoop loop;
	};
	std::vector<Move> moves;
	for (int k = 0; k < (int)stmts.size(); k++) {
		for (const auto &[name, expr] : subs[k]) {
			(void)expr;
			SiblingLoop loop = find_sibling_loop(scop, k, name);
			if (loop.error.empty()) {
				moves.push_back({k, loop});
				break;
			}
		}
	}
	try {
		for (const Move &mv : moves) {
			int n = mv.loop.depth;
			long sb = 0;
			scattering_constant(stmts[mv.stmt]->scattering, 2 * n, sb);
			if (2 * n + 2 >= stmts[mv.stmt]->scattering->nb_output_dims)
				throw std::runtime_error("skew: cannot move statement " + statement_label(mv.stmt) +
										 " into its sibling loop: its scattering has no dimension " +
										 std::to_string(2 * n + 2));
			long lo = std::min(sb, mv.loop.beta), hi = std::max(sb, mv.loop.beta);
			// Another statement between S and the loop would change order.
			for (int k = 0; k < (int)stmts.size(); k++) {
				long b = 0, ob = 0, kb = 0;
				bool is_same_outer = (int)statement_iterators(stmts[k]).size() >= n;
				for (int d = 0; d < n && is_same_outer; d++)
					is_same_outer = scattering_constant(stmts[k]->scattering, 2 * d, b) &&
									scattering_constant(stmts[mv.stmt]->scattering, 2 * d, ob) && b == ob;
				bool was_moved = std::any_of(moves.begin(), moves.end(), [&](const Move &m) { return m.stmt == k; });
				if (is_same_outer && !was_moved && scattering_constant(stmts[k]->scattering, 2 * n, kb) && kb > lo &&
					kb < hi)
					throw std::runtime_error("skew: statement " + statement_label(mv.stmt) +
											 " cannot move into its sibling loop past statement " + statement_label(k));
			}
		}
	} catch (const std::exception &e) {
		logger_->error("{}", e.what());
		isl_ctx_free(ctx);
		throw;
	}

	for (size_t k = 0; k < stmts.size(); k++) {
		osl_relation_p new_scat = skew_statement_scattering(*logger_, transform_, stmts[k], param_names, subs[k]);
		if (!new_scat) {
			isl_ctx_free(ctx);
			throw std::runtime_error("skew: failed to skew a statement scattering");
		}
		osl_relation_free(stmts[k]->scattering);
		stmts[k]->scattering = new_scat;
	}

	// Renumber beta 2n+2 of each loop that receives statements: the ones
	// before it first, then the loop's own in their order, then the ones after.
	std::map<int, std::vector<const Move *>> by_loop; // first statement of the loop -> moves
	for (const Move &mv : moves)
		by_loop[mv.loop.stmts.front()].push_back(&mv);
	for (const auto &[first, mvs] : by_loop) {
		(void)first;
		const SiblingLoop &loop = mvs.front()->loop;
		int n = loop.depth;
		int o = 2 * n + 2;
		std::vector<long> inner;
		for (int k : loop.stmts) {
			long v = 0;
			scattering_constant(stmts[k]->scattering, o, v);
			inner.push_back(v);
		}
		std::vector<long> distinct = inner;
		std::sort(distinct.begin(), distinct.end());
		distinct.erase(std::unique(distinct.begin(), distinct.end()), distinct.end());
		long n_before = 0;
		for (const Move *mv : mvs)
			n_before += mv->loop.is_before ? 1 : 0;
		for (size_t t = 0; t < loop.stmts.size(); t++) {
			long rank = std::lower_bound(distinct.begin(), distinct.end(), inner[t]) - distinct.begin();
			set_scattering_constant(stmts[loop.stmts[t]]->scattering, o, n_before + rank);
		}
		long next_before = 0, next_after = n_before + (long)distinct.size();
		for (const Move *mv : mvs) { // scop order: the textual order
			osl_relation_p scat = stmts[mv->stmt]->scattering;
			set_scattering_constant(scat, 2 * n, loop.beta);
			set_scattering_constant(scat, o, mv->loop.is_before ? next_before++ : next_after++);
		}
	}

	check_cone(*logger_, ctx, scop);

	isl_ctx_free(ctx);
	return std::move(bundle);
}
