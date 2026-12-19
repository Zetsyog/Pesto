/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "ir/schedule_tree.hpp"

#include "ir/dependences.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <map>
#include <optional>
#include <utility>

#include "ir/isl_cpp.hpp"

#include <osl/body.h>
#include <osl/extensions/extbody.h>
#include <osl/generic.h>
#include <osl/statement.h>
#include <osl/strings.h>

namespace pesto::ir::detail {

namespace {

using isl::manage;

/* ---- Statement bodies ------------------------------------------------------------------------ */

/** The text of a statement's body expression, or "" when it has none. */
std::string body_text(const osl_statement *stmt) {
	const auto *body = static_cast<const osl_body *>(osl_generic_lookup(stmt->extension, OSL_URI_BODY));
	if (body == nullptr) {
		const auto *extbody = static_cast<const osl_extbody *>(osl_generic_lookup(stmt->extension, OSL_URI_EXTBODY));
		if (extbody != nullptr)
			body = extbody->body;
	}
	std::string text;
	if (body != nullptr && body->expression != nullptr) {
		for (std::size_t i = 0; i < osl_strings_size(body->expression); ++i)
			text += body->expression->string[i];
	}
	return text;
}

bool is_identifier_char(char c) {
	return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

/** Whether `text` holds `name` as a whole identifier. */
bool names_identifier(std::string_view text, std::string_view name) {
	for (std::size_t pos = text.find(name); pos != std::string_view::npos; pos = text.find(name, pos + 1)) {
		const bool starts = pos == 0 || !is_identifier_char(text[pos - 1]);
		const std::size_t end = pos + name.size();
		const bool ends = end == text.size() || !is_identifier_char(text[end]);
		if (starts && ends)
			return true;
	}
	return false;
}

/* ---- Affine helpers -------------------------------------------------------------------------- */

/** Whether some piece of `pa` involves an integer division. */
bool has_div(const isl::pw_aff &pa) {
	bool found = false;
	isl_pw_aff_foreach_piece(
		pa.get(),
		+[](isl_set *set, isl_aff *aff, void *user) -> isl_stat {
			if (isl_aff_dim(aff, isl_dim_div) > 0)
				*static_cast<bool *>(user) = true;
			isl_set_free(set);
			isl_aff_free(aff);
			return isl_stat_ok;
		},
		&found);
	return found;
}

/**
 * Dim `d` of `domain`, as a function of its other dims, if it is a floor of them: single-valued,
 * involving a division, and in no equality of the domain's affine hull. The last rules out
 * skewed iterators (`4t = fk0 + fk1`), exact functions of the others.
 */
std::optional<isl::pw_aff> tile_function(const isl::set &domain, int d) {
	isl_basic_set *hull = isl_set_affine_hull(domain.copy());
	const isl_bool in_equality = isl_basic_set_involves_dims(hull, isl_dim_set, d, 1);
	isl_basic_set_free(hull);
	if (in_equality != isl_bool_false)
		return std::nullopt;
	isl_map *m = isl_map_from_domain(domain.copy());
	m = isl_map_move_dims(m, isl_dim_out, 0, isl_dim_in, d, 1);
	isl::map map = manage(m);
	if (isl_map_is_empty(map.get()) == isl_bool_true || isl_map_is_single_valued(map.get()) != isl_bool_true)
		return std::nullopt;
	isl::pw_multi_aff pma = manage(isl_pw_multi_aff_from_map(map.copy()));
	isl::pw_aff pa = manage(isl_pw_multi_aff_get_pw_aff(pma.get(), 0));
	if (!has_div(pa))
		return std::nullopt;
	return pa;
}

/** The value of `pa` if it is the same integer constant on all its domain, or 0 on an empty one. */
std::optional<isl::val> constant_value(const isl::pw_aff &pa) {
	isl_set *range = isl_map_range(isl_map_from_pw_aff(pa.copy()));
	if (isl_set_is_empty(range) == isl_bool_true) {
		isl_ctx *ctx = isl_set_get_ctx(range);
		isl_set_free(range);
		return manage(isl_val_zero(ctx));
	}
	range = isl_set_detect_equalities(range);
	isl::val v = manage(isl_set_plain_get_val_if_fixed(range, isl_dim_set, 0));
	isl_set_free(range);
	if (v.is_null() || isl_val_is_int(v.get()) != isl_bool_true)
		return std::nullopt;
	return v;
}

bool same_function(const isl::pw_aff &a, const isl::pw_aff &b) {
	isl_map *ma = isl_map_from_pw_aff(a.copy());
	isl_map *mb = isl_map_from_pw_aff(b.copy());
	const isl_bool equal = isl_map_is_equal(ma, mb);
	isl_map_free(ma);
	isl_map_free(mb);
	return equal == isl_bool_true;
}

/**
 * Whether `tile` is floor(`point` / s) for one integer s > 1 on all of its domain, every piece the
 * same s. Sets `s`.
 */
bool is_floor_of(const isl::pw_aff &tile, const isl::pw_aff &point, long *s) {
	struct Data {
		const isl::pw_aff *point;
		long s;
		bool ok;
		int pieces;
	} data{&point, 0, true, 0};
	isl_pw_aff_foreach_piece(
		tile.get(),
		+[](isl_set *set, isl_aff *aff, void *user) -> isl_stat {
			auto *data = static_cast<Data *>(user);
			++data->pieces;
			isl::set dom = manage(set);
			isl::aff a = manage(aff);
			if (isl_aff_dim(a.get(), isl_dim_div) != 1) {
				data->ok = false;
				return isl_stat_error;
			}
			isl::aff div = manage(isl_aff_get_div(a.get(), 0));
			isl::val den = manage(isl_aff_get_denominator_val(div.get()));
			if (isl_val_is_int(den.get()) != isl_bool_true || isl_val_cmp_si(den.get(), 1) <= 0) {
				data->ok = false;
				return isl_stat_error;
			}
			const long s = isl_val_get_num_si(den.get());
			if (data->s != 0 && data->s != s) {
				data->ok = false;
				return isl_stat_error;
			}
			data->s = s;
			// The piece is floor(e/s), and e is the point member on the piece.
			isl::pw_aff floor_piece =
				manage(isl_pw_aff_intersect_domain(isl_pw_aff_from_aff(isl_aff_floor(div.copy())), dom.copy()));
			isl::pw_aff piece = manage(isl_pw_aff_intersect_domain(isl_pw_aff_from_aff(a.copy()), dom.copy()));
			isl::aff e = manage(isl_aff_scale_val(div.copy(), den.copy()));
			isl::pw_aff e_piece = manage(isl_pw_aff_intersect_domain(isl_pw_aff_from_aff(e.copy()), dom.copy()));
			isl::pw_aff point_piece = manage(isl_pw_aff_intersect_domain(data->point->copy(), dom.copy()));
			if (!same_function(piece, floor_piece) || !same_function(e_piece, point_piece)) {
				data->ok = false;
				return isl_stat_error;
			}
			return isl_stat_ok;
		},
		&data);
	*s = data.s;
	return data.ok && data.pieces > 0;
}

/** The pw_affs of `upa`, one per statement. */
std::vector<isl::pw_aff> pieces_of(const isl::union_pw_aff &upa) {
	std::vector<isl::pw_aff> result;
	isl_union_pw_aff_foreach_pw_aff(
		upa.get(),
		+[](isl_pw_aff *pa, void *user) -> isl_stat {
			static_cast<std::vector<isl::pw_aff> *>(user)->push_back(manage(pa));
			return isl_stat_ok;
		},
		&result);
	return result;
}

/** The member functions of a band node. */
std::vector<isl::union_pw_aff> band_members(const isl::schedule_node &node) {
	isl::multi_union_pw_aff mupa = manage(isl_schedule_node_band_get_partial_schedule(node.get()));
	std::vector<isl::union_pw_aff> members;
	const isl_size n = isl_multi_union_pw_aff_size(mupa.get());
	for (isl_size j = 0; j < n; ++j)
		members.push_back(manage(isl_multi_union_pw_aff_get_union_pw_aff(mupa.get(), j)));
	return members;
}

/**
 * For each member of `tiles`, the member of `points` it tiles, `floor(point / s)` in every
 * statement, or nullopt. When both are the same band (`same_band`), only later members are
 * candidates.
 */
std::vector<std::optional<std::size_t>> tiled_members(const std::vector<isl::union_pw_aff> &tiles,
													  const std::vector<isl::union_pw_aff> &points, bool same_band) {
	std::vector<std::optional<std::size_t>> result(tiles.size());
	for (std::size_t j = 0; j < tiles.size(); ++j) {
		const std::vector<isl::pw_aff> tile_pieces = pieces_of(tiles[j]);
		if (tile_pieces.empty())
			continue;
		for (std::size_t b = same_band ? j + 1 : 0; b < points.size() && !result[j]; ++b) {
			bool all = true;
			long size = 0;
			for (const isl::pw_aff &t : tile_pieces) {
				isl::pw_aff p = manage(isl_union_pw_aff_extract_pw_aff(points[b].get(), isl_pw_aff_get_space(t.get())));
				long s = 0;
				if (p.is_null() || !is_floor_of(t, p, &s) || (size != 0 && s != size)) {
					all = false;
					break;
				}
				size = s;
			}
			if (all)
				result[j] = b;
		}
	}
	return result;
}

/* ---- Dependences at a band --------------------------------------------------------------------- */

/**
 * The distances, in the band's members, of the dependences that reach `band` uncarried: both ends
 * below the band, the same values in every outer band.
 */
isl::set band_deltas(const isl::schedule_node &band, const isl::union_map &deps) {
	isl_union_set *dom = isl_schedule_node_get_domain(band.get());
	isl_union_map *d = isl_union_map_intersect_domain(deps.copy(), isl_union_set_copy(dom));
	d = isl_union_map_intersect_range(d, dom);
	isl_union_map *prefix = isl_schedule_node_get_prefix_schedule_union_map(band.get());
	isl_union_map *reverse = isl_union_map_reverse(isl_union_map_copy(prefix));
	isl_union_map *same = isl_union_map_apply_range(prefix, reverse);
	d = isl_union_map_intersect(d, same);
	isl_union_map *b = isl_schedule_node_band_get_partial_schedule_union_map(band.get());
	d = isl_union_map_apply_domain(d, isl_union_map_copy(b));
	d = isl_union_map_apply_range(d, b);
	isl_union_set *deltas = isl_union_map_deltas(d);
	isl_space *space = isl_schedule_node_band_get_space(band.get());
	isl_set *delta = isl_union_set_extract_set(deltas, space);
	isl_union_set_free(deltas);
	return manage(delta);
}

bool has_negative(const isl::set &delta, int member) {
	isl_set *neg = isl_set_upper_bound_si(delta.copy(), isl_dim_set, member, -1);
	const bool found = isl_set_is_empty(neg) != isl_bool_true;
	isl_set_free(neg);
	return found;
}

bool has_nonzero(const isl::set &delta, int member) {
	if (has_negative(delta, member))
		return true;
	isl_set *pos = isl_set_lower_bound_si(delta.copy(), isl_dim_set, member, 1);
	const bool found = isl_set_is_empty(pos) != isl_bool_true;
	isl_set_free(pos);
	return found;
}

/* ---- Building -------------------------------------------------------------------------------- */

struct Statement {
	isl::set domain;			   // within the context
	std::vector<isl::pw_aff> dims; // the scattering, padded with zeros
};

class TreeBuilder {
  public:
	TreeBuilder(const IslScop &scop) : scop_(scop) {
		isl::set context = manage(scop.context());
		std::size_t longest = 0;
		for (std::size_t i = 0; i < scop.statement_count(); ++i) {
			const std::string name = statement_name(i);
			Statement s;
			s.domain = manage(scop.domain(i)).intersect_params(context);
			isl::map sched = manage(isl_map_intersect_domain(scop.scattering(i), s.domain.copy()));
			if (isl_map_is_single_valued(sched.get()) != isl_bool_true)
				throw ConversionError(std::format("{}: the scattering is not a function of the domain", name));
			isl::pw_multi_aff pma = manage(isl_pw_multi_aff_from_map(sched.copy()));
			const isl_size n = isl_pw_multi_aff_dim(pma.get(), isl_dim_out);
			for (isl_size j = 0; j < n; ++j)
				s.dims.push_back(manage(isl_pw_multi_aff_get_pw_aff(pma.get(), j)));
			longest = std::max(longest, static_cast<std::size_t>(n));
			statements_.push_back(std::move(s));
		}
		for (Statement &s : statements_) {
			while (s.dims.size() < longest) {
				isl_space *space = isl_set_get_space(s.domain.get());
				isl_aff *zero = isl_aff_zero_on_domain(isl_local_space_from_space(space));
				s.dims.push_back(manage(isl_pw_aff_intersect_domain(isl_pw_aff_from_aff(zero), s.domain.copy())));
			}
		}
		dim_count_ = longest;
	}

	isl::schedule build() {
		std::vector<std::size_t> all;
		for (std::size_t i = 0; i < statements_.size(); ++i)
			all.push_back(i);
		isl::schedule tree = build(all, 0);
		return manage(isl_schedule_insert_context(tree.release(), scop_.context()));
	}

  private:
	isl::union_set domain_of(const std::vector<std::size_t> &group) const {
		isl::union_set result = manage(isl_union_set_empty(scop_.param_space()));
		for (std::size_t i : group)
			result = result.unite(isl::union_set(statements_[i].domain));
		return result;
	}

	/** The value of dim `k` in each statement of `group` if it is constant in all of them. */
	std::optional<std::vector<isl::val>> constants(const std::vector<std::size_t> &group, std::size_t k) const {
		std::vector<isl::val> values;
		for (std::size_t i : group) {
			std::optional<isl::val> v = constant_value(statements_[i].dims[k]);
			if (!v)
				return std::nullopt;
			values.push_back(*v);
		}
		return values;
	}

	isl::multi_union_pw_aff band_schedule(const std::vector<std::size_t> &group,
										  const std::vector<std::size_t> &dims) const {
		isl_ctx *ctx = scop_.ctx();
		isl_union_pw_aff_list *list = isl_union_pw_aff_list_alloc(ctx, (int)dims.size());
		for (std::size_t k : dims) {
			isl_union_pw_aff *upa = isl_union_pw_aff_empty(scop_.param_space());
			for (std::size_t i : group)
				upa = isl_union_pw_aff_union_add(upa, isl_union_pw_aff_from_pw_aff(statements_[i].dims[k].copy()));
			list = isl_union_pw_aff_list_add(list, upa);
		}
		isl_space *space =
			isl_space_add_dims(isl_space_set_from_params(scop_.param_space()), isl_dim_set, (unsigned)dims.size());
		return manage(isl_multi_union_pw_aff_from_union_pw_aff_list(space, list));
	}

	isl::schedule build(const std::vector<std::size_t> &group, std::size_t k) const {
		std::vector<std::size_t> band;
		std::optional<std::vector<isl::val>> sequence_values;
		for (; k < dim_count_; ++k) {
			std::optional<std::vector<isl::val>> values = constants(group, k);
			if (!values) {
				band.push_back(k);
				continue;
			}
			const bool all_equal = std::ranges::all_of(*values, [&](const isl::val &v) {
				return isl_val_eq(v.get(), values->front().get()) == isl_bool_true;
			});
			if (all_equal)
				continue; // the same value everywhere: orders nothing
			sequence_values = std::move(values);
			break;
		}

		isl::schedule child;
		if (sequence_values) {
			// One child per value, in increasing order.
			std::vector<std::pair<isl::val, std::vector<std::size_t>>> children;
			for (std::size_t g = 0; g < group.size(); ++g) {
				const isl::val &v = (*sequence_values)[g];
				auto it = std::ranges::find_if(
					children, [&](const auto &c) { return isl_val_eq(c.first.get(), v.get()) == isl_bool_true; });
				if (it == children.end())
					children.emplace_back(v, std::vector<std::size_t>{group[g]});
				else
					it->second.push_back(group[g]);
			}
			std::ranges::sort(children, [](const auto &a, const auto &b) {
				return isl_val_lt(a.first.get(), b.first.get()) == isl_bool_true;
			});
			for (const auto &[value, members] : children) {
				isl::schedule part = build(members, k + 1);
				child = child.is_null() ? part : manage(isl_schedule_sequence(child.release(), part.release()));
			}
		} else {
			child = manage(isl_schedule_from_domain(domain_of(group).release()));
		}
		if (!band.empty())
			child = manage(isl_schedule_insert_partial_schedule(child.release(), band_schedule(group, band).release()));
		return child;
	}

	const IslScop &scop_;
	std::vector<Statement> statements_;
	std::size_t dim_count_ = 0;
};

/* ---- Marking --------------------------------------------------------------------------------- */

isl::id mark_id(isl_ctx *ctx, std::string_view name) {
	return manage(isl_id_alloc(ctx, std::string(name).c_str(), nullptr));
}

/**
 * Splits a band whose first members tile its last ones into a tile band and a point band, under a
 * "tile" and a "point" mark. Returns the "tile" mark, or nullopt when the band is not tiled.
 */
std::optional<isl::schedule_node> split_tiles(const isl::schedule_node &band) {
	const std::vector<isl::union_pw_aff> members = band_members(band);
	const std::size_t n = members.size();
	if (n < 2)
		return std::nullopt;
	const std::vector<std::optional<std::size_t>> tiled = tiled_members(members, members, true);
	std::size_t k = 0;
	while (k < n && tiled[k])
		++k;
	// The longest prefix whose members tile distinct members after it.
	for (; k > 0; --k) {
		std::vector<std::size_t> targets;
		bool ok = true;
		for (std::size_t j = 0; j < k && ok; ++j) {
			ok = *tiled[j] >= k && !std::ranges::contains(targets, *tiled[j]);
			targets.push_back(*tiled[j]);
		}
		if (ok)
			break;
	}
	if (k == 0 || k == n)
		return std::nullopt;

	isl_ctx *ctx = isl_schedule_node_get_ctx(band.get());
	isl_schedule_node *node = isl_schedule_node_band_split(band.copy(), (int)k);
	node = isl_schedule_node_child(node, 0);
	node = isl_schedule_node_insert_mark(node, mark_id(ctx, kPointMark).release());
	node = isl_schedule_node_parent(node);
	node = isl_schedule_node_insert_mark(node, mark_id(ctx, kTileMark).release());
	return manage(node);
}

/** Sets the permutable and coincident flags of a band, first splitting off its permutable prefix. */
isl::schedule_node set_band_flags(isl::schedule_node band, const isl::union_map &deps) {
	const isl::set delta = band_deltas(band, deps);
	const int n = isl_schedule_node_band_n_member(band.get());
	int first_negative = n;
	for (int j = 0; j < n; ++j) {
		if (has_negative(delta, j)) {
			first_negative = j;
			break;
		}
	}
	isl_schedule_node *node = band.release();
	// A negative first member (an illegal schedule) is a band on its own, not permutable.
	const int split = first_negative == 0 ? 1 : first_negative;
	if (split < n)
		node = isl_schedule_node_band_split(node, split);
	const int members = isl_schedule_node_band_n_member(node);
	node = isl_schedule_node_band_set_permutable(node, first_negative > 0 ? 1 : 0);
	for (int j = 0; j < members; ++j)
		node = isl_schedule_node_band_member_set_coincident(node, j, has_nonzero(delta, j) ? 0 : 1);
	return manage(node);
}

isl::schedule_node mark_subtree(isl::schedule_node node, const isl::union_map &deps) {
	if (isl_schedule_node_get_type(node.get()) == isl_schedule_node_band) {
		if (std::optional<isl::schedule_node> tile = split_tiles(node))
			node = *tile;
		else
			node = set_band_flags(node, deps);
	}
	const isl_size n = isl_schedule_node_n_children(node.get());
	for (isl_size i = 0; i < n; ++i) {
		isl::schedule_node child = manage(isl_schedule_node_child(node.release(), i));
		child = mark_subtree(child, deps);
		node = manage(isl_schedule_node_parent(child.release()));
	}
	return node;
}

/** The indices of the statements that reach `node`. */
std::vector<std::size_t> statements_at(const isl::schedule_node &node) {
	std::vector<std::size_t> result;
	isl_union_set *dom = isl_schedule_node_get_domain(node.get());
	isl_union_set_foreach_set(
		dom,
		+[](isl_set *set, void *user) -> isl_stat {
			const char *name = isl_set_get_tuple_name(set);
			if (name != nullptr) {
				if (std::optional<std::size_t> i = parse_statement_name(name))
					static_cast<std::vector<std::size_t> *>(user)->push_back(*i);
			}
			isl_set_free(set);
			return isl_stat_ok;
		},
		&result);
	isl_union_set_free(dom);
	std::ranges::sort(result);
	return result;
}

std::string mark_name(const isl::schedule_node &node) {
	isl_id *id = isl_schedule_node_mark_get_id(node.get());
	std::string name = id != nullptr && isl_id_get_name(id) != nullptr ? isl_id_get_name(id) : "";
	isl_id_free(id);
	return name;
}

isl::schedule_node child_of(const isl::schedule_node &node, int i) {
	return manage(isl_schedule_node_child(node.copy(), i));
}

isl_schedule_node_type type_of(const isl::schedule_node &node) {
	return isl_schedule_node_get_type(node.get());
}

/* ---- Flattening ------------------------------------------------------------------------------ */

void collect_parallel(const isl::schedule_node &node, std::size_t pos, bool is_inside,
					  std::vector<ParallelLoop> &loops) {
	const isl_schedule_node_type type = type_of(node);
	const isl_size n_children = isl_schedule_node_n_children(node.get());
	if (type == isl_schedule_node_band) {
		const int n = isl_schedule_node_band_n_member(node.get());
		if (!is_inside) {
			for (int j = 0; j < n; ++j) {
				if (isl_schedule_node_band_member_get_coincident(node.get(), j) == isl_bool_true) {
					loops.push_back(ParallelLoop{.dim = pos + j, .statements = statements_at(node)});
					is_inside = true;
					break;
				}
			}
		}
		pos += n;
	} else if (type == isl_schedule_node_sequence || type == isl_schedule_node_set) {
		pos += 1;
	}
	for (isl_size i = 0; i < n_children; ++i)
		collect_parallel(child_of(node, i), pos, is_inside, loops);
}

/* ---- Checking -------------------------------------------------------------------------------- */

class ContractChecker {
  public:
	ContractChecker(const isl::union_map &deps) : deps_(deps) {}

	void check(const isl::schedule_node &node, std::string_view path) {
		const isl_schedule_node_type type = type_of(node);
		if (type == isl_schedule_node_band)
			check_band(node, path);
		else if (type == isl_schedule_node_mark)
			check_mark(node, path);
		const isl_size n = isl_schedule_node_n_children(node.get());
		for (isl_size i = 0; i < n; ++i)
			check(child_of(node, i), std::format("{}/{}", path, i));
	}

	std::vector<std::string> violations;

  private:
	void check_band(const isl::schedule_node &band, std::string_view path) {
		const std::vector<isl::union_pw_aff> members = band_members(band);
		for (std::size_t j = 0; j < members.size(); ++j) {
			std::optional<isl::val> common;
			bool is_scalar = true;
			for (const isl::pw_aff &pa : pieces_of(members[j])) {
				std::optional<isl::val> v = constant_value(pa);
				if (!v || (common && isl_val_eq(v->get(), common->get()) != isl_bool_true)) {
					is_scalar = false;
					break;
				}
				common = v;
			}
			if (is_scalar && members.size() > 0)
				violations.push_back(std::format("{}: band member {} is a scalar dim", path, j));
		}
		const isl::set delta = band_deltas(band, deps_);
		const bool is_permutable = isl_schedule_node_band_get_permutable(band.get()) == isl_bool_true;
		for (std::size_t j = 0; j < members.size(); ++j) {
			if (is_permutable && members.size() > 1 && has_negative(delta, (int)j))
				violations.push_back(
					std::format("{}: band marked permutable, but a dependence goes backwards in member {}", path, j));
			if (isl_schedule_node_band_member_get_coincident(band.get(), (int)j) == isl_bool_true &&
				has_nonzero(delta, (int)j))
				violations.push_back(
					std::format("{}: member {} marked coincident, but a dependence crosses it", path, j));
		}
	}

	void check_mark(const isl::schedule_node &mark, std::string_view path) {
		const std::string name = mark_name(mark);
		if (name == kPointMark) {
			isl::schedule_node parent = manage(isl_schedule_node_parent(mark.copy()));
			isl::schedule_node grand = manage(isl_schedule_node_parent(parent.copy()));
			if (type_of(parent) != isl_schedule_node_band || type_of(grand) != isl_schedule_node_mark ||
				mark_name(grand) != kTileMark)
				violations.push_back(std::format("{}: a \"point\" mark not right below a tile band", path));
			return;
		}
		if (name != kTileMark)
			return;
		isl::schedule_node tile = child_of(mark, 0);
		if (type_of(tile) != isl_schedule_node_band) {
			violations.push_back(std::format("{}: a \"tile\" mark not above a band", path));
			return;
		}
		isl::schedule_node point_mark = child_of(tile, 0);
		if (type_of(point_mark) != isl_schedule_node_mark || mark_name(point_mark) != kPointMark) {
			violations.push_back(std::format("{}: a tile band without a \"point\" mark below it", path));
			return;
		}
		isl::schedule_node point = child_of(point_mark, 0);
		if (type_of(point) != isl_schedule_node_band) {
			violations.push_back(std::format("{}: a \"point\" mark not above a band", path));
			return;
		}
		const std::vector<std::optional<std::size_t>> tiled =
			tiled_members(band_members(tile), band_members(point), false);
		std::vector<std::size_t> targets;
		for (std::size_t j = 0; j < tiled.size(); ++j) {
			if (!tiled[j] || std::ranges::contains(targets, *tiled[j]))
				violations.push_back(std::format("{}: tile member {} is not floor(point member / size)", path, j));
			else
				targets.push_back(*tiled[j]);
		}
		if (isl_schedule_node_band_get_permutable(tile.get()) != isl_bool_true ||
			isl_schedule_node_band_get_permutable(point.get()) != isl_bool_true)
			violations.push_back(std::format("{}: tile and point bands must be permutable", path));
	}

	const isl::union_map &deps_;
};

} // namespace

int fold_tile_dims(IslScop &scop, const osl_scop *source) {
	int folded = 0;
	std::size_t index = 0;
	for (const osl_statement *stmt = source->statement; stmt != nullptr && index < scop.statement_count();
		 stmt = stmt->next, ++index) {
		const std::string text = body_text(stmt);
		if (text.empty())
			continue; // without a body, nothing says which dims the statement uses
		try {
			for (bool is_folding = true; is_folding;) {
				is_folding = false;
				isl::set domain = manage(scop.domain(index));
				const isl_size n = isl_set_dim(domain.get(), isl_dim_set);
				for (isl_size d = 0; d < n; ++d) {
					const char *name = isl_set_get_dim_name(domain.get(), isl_dim_set, d);
					if (name == nullptr || names_identifier(text, name) || !tile_function(domain, d))
						continue;
					isl_map *p = isl_set_identity(domain.copy());
					p = isl_map_project_out(p, isl_dim_out, d, 1);
					p = isl_map_set_tuple_name(p, isl_dim_out, statement_name(index).c_str());
					isl::map project = manage(p);
					isl::map embed = project.reverse();
					std::vector<isl_map *> accesses;
					for (std::size_t k = 0; k < scop.access_count(index); ++k)
						accesses.push_back(isl_map_apply_range(embed.copy(), scop.access(index, k)));
					scop.set_statement(index, isl_set_apply(domain.copy(), project.copy()),
									   isl_map_apply_range(embed.copy(), scop.scattering(index)), std::move(accesses));
					++folded;
					is_folding = true;
					break;
				}
			}
		} catch (const isl::exception &e) {
			throw ConversionError(std::format("{}: folding tile dims: {}", statement_name(index), e.what()));
		}
	}
	return folded;
}

__isl_give isl_schedule *build_schedule_tree(const IslScop &scop, __isl_keep isl_union_map *dependences) {
	try {
		isl::schedule tree = TreeBuilder(scop).build();
		isl::union_map deps = isl::manage_copy(dependences);
		isl::schedule_node root = manage(isl_schedule_get_root(tree.get()));
		root = mark_subtree(root, deps);
		return isl_schedule_node_get_schedule(root.get());
	} catch (const isl::exception &e) {
		throw ConversionError(std::format("building the schedule tree: {}", e.what()));
	}
}

std::vector<ParallelLoop> parallel_loops(__isl_keep isl_schedule *schedule) {
	std::vector<ParallelLoop> loops;
	isl::schedule_node root = manage(isl_schedule_get_root(schedule));
	collect_parallel(root, 0, false, loops);
	return loops;
}

std::vector<std::string> check_contract(const IslScop &scop, __isl_keep isl_schedule *schedule,
										__isl_keep isl_union_map *dependences) {
	try {
		isl::union_map deps = isl::manage_copy(dependences);
		isl::schedule_node root = manage(isl_schedule_get_root(schedule));
		ContractChecker checker(deps);

		if (type_of(root) != isl_schedule_node_domain) {
			checker.violations.push_back("the root is not a domain node");
		} else {
			isl::union_set domain = manage(isl_schedule_node_domain_get_domain(root.get()));
			isl::union_set expected = manage(scop.domains());
			if (isl_union_set_is_equal(domain.get(), expected.get()) != isl_bool_true)
				checker.violations.push_back("the root domain is not the statement domains within the context");
		}

		// Legality: every dependence goes forward in the schedule.
		isl::union_map map = manage(pad_schedule(isl_schedule_get_map(schedule)));
		isl::union_map forward = manage(isl_union_map_lex_lt_union_map(map.copy(), map.copy()));
		if (isl_union_map_is_subset(deps.get(), forward.get()) != isl_bool_true)
			checker.violations.push_back("the schedule does not respect every dependence");

		// Domains hold no tile dims.
		for (std::size_t i = 0; i < scop.statement_count(); ++i) {
			isl::set domain = manage(scop.domain(i));
			const isl_size n = isl_set_dim(domain.get(), isl_dim_set);
			for (isl_size d = 0; d < n; ++d) {
				const char *name = isl_set_get_dim_name(domain.get(), isl_dim_set, d);
				if (tile_function(domain, d))
					checker.violations.push_back(std::format("{}: domain dim {} ({}) is a tile dim", statement_name(i),
															 d, name != nullptr ? name : "?"));
			}
		}

		checker.check(root, "");
		return std::move(checker.violations);
	} catch (const isl::exception &e) {
		return {std::format("isl failed while checking: {}", e.what())};
	}
}

} // namespace pesto::ir::detail
