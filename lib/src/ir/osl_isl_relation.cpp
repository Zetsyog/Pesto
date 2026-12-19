/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "ir/osl_isl_relation.hpp"

#include <charconv>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ir/isl_cpp.hpp"
#include <isl/mat.h>

#include <osl/macros.h>
#include <osl/relation.h>

#include <pesto/ir/OslIsl.hpp>

namespace pesto::ir::detail {

namespace {

/** Throws ConversionError with `what` and isl's last error message when `object` is null. */
template <typename T> T *check(T *object, isl_ctx *ctx, std::string_view what) {
	if (object == nullptr) {
		const char *msg = isl_ctx_last_error_msg(ctx);
		throw ConversionError(std::format("{}: isl failed{}{}", what, msg ? ": " : "", msg ? msg : ""));
	}
	return object;
}

/** Runs `body`, turning the isl::exception of the C++ bindings into a ConversionError. */
template <typename F> auto guarded(std::string_view what, F &&body) {
	try {
		return std::forward<F>(body)();
	} catch (const isl::exception &e) {
		throw ConversionError(std::format("{}: {}", what, e.what()));
	}
}

struct MatDeleter {
	void operator()(isl_mat *mat) const {
		isl_mat_free(mat);
	}
};
using Mat = std::unique_ptr<isl_mat, MatDeleter>;

struct RelationDeleter {
	void operator()(osl_relation_p relation) const {
		osl_relation_free(relation);
	}
};
using Relation = std::unique_ptr<osl_relation, RelationDeleter>;

bool is_supported_precision(int precision) {
	return precision == OSL_PRECISION_SP || precision == OSL_PRECISION_DP || precision == OSL_PRECISION_MP;
}

/** Checks that `part` has the dimensions of the space, and as many columns as dimensions. */
void check_part(const osl_relation *part, int index, int precision, isl_size n_out, isl_size n_in, isl_size n_param) {
	auto fail = [&](std::string_view why) { throw ConversionError(std::format("relation part {}: {}", index, why)); };
	if (part->precision != precision)
		fail(std::format("precision {} differs from the first part's ({})", part->precision, precision));
	if (part->nb_output_dims < 0 || part->nb_input_dims < 0 || part->nb_local_dims < 0 || part->nb_parameters < 0)
		fail("undefined dimension count");
	if (part->nb_output_dims != n_out)
		fail(std::format("{} output dims, expected {}", part->nb_output_dims, n_out));
	if (part->nb_input_dims != n_in)
		fail(std::format("{} input dims, expected {}", part->nb_input_dims, n_in));
	if (part->nb_parameters != n_param)
		fail(std::format("{} parameters, expected {}", part->nb_parameters, n_param));
	const int expected_columns =
		2 + part->nb_output_dims + part->nb_input_dims + part->nb_local_dims + part->nb_parameters;
	if (part->nb_columns != expected_columns)
		fail(std::format("{} columns, expected {} for its dimensions", part->nb_columns, expected_columns));
	if (part->nb_rows < 0 || (part->nb_rows > 0 && part->m == nullptr))
		fail("no constraint matrix");
}

/** The basic map of one part: its equalities and inequalities, its local dims as existentials. */
isl::basic_map part_to_basic_map(const osl_relation *part, const isl::space &space) {
	isl_ctx *ctx = space.ctx().get();
	const int precision = part->precision;
	int n_eq = 0;
	for (int i = 0; i < part->nb_rows; ++i) {
		if (osl_int_zero(precision, part->m[i][0]))
			++n_eq;
		else if (!osl_int_one(precision, part->m[i][0]))
			throw ConversionError(std::format("row {}: first column must be 0 or 1", i));
	}
	const int n_ineq = part->nb_rows - n_eq;
	const int n_col = part->nb_columns - 1;

	Mat eq(check(isl_mat_alloc(ctx, n_eq, n_col), ctx, "isl_mat_alloc"));
	Mat ineq(check(isl_mat_alloc(ctx, n_ineq, n_col), ctx, "isl_mat_alloc"));
	int eq_row = 0;
	int ineq_row = 0;
	for (int i = 0; i < part->nb_rows; ++i) {
		const bool is_eq = osl_int_zero(precision, part->m[i][0]);
		Mat &mat = is_eq ? eq : ineq;
		const int row = is_eq ? eq_row++ : ineq_row++;
		for (int j = 0; j < n_col; ++j) {
			isl_val *v = osl_int_to_val(ctx, precision, part->m[i][1 + j]);
			mat.reset(check(isl_mat_set_element_val(mat.release(), row, j, v), ctx, "isl_mat_set_element_val"));
		}
	}

	isl_basic_map *bmap = isl_basic_map_from_constraint_matrices(
		space.copy(), eq.release(), ineq.release(), isl_dim_out, isl_dim_in, isl_dim_div, isl_dim_param, isl_dim_cst);
	return isl::manage(check(bmap, ctx, "isl_basic_map_from_constraint_matrices"));
}

/** Fills row `row` of `part` with `e/i` then the elements of row `mat_row` of `mat`. */
void fill_row(osl_relation_p part, int row, bool is_eq, isl_mat *mat, int mat_row) {
	const int precision = part->precision;
	osl_int_set_si(precision, &part->m[row][0], is_eq ? 0 : 1);
	const isl_size n_col = isl_mat_cols(mat);
	for (isl_size j = 0; j < n_col; ++j) {
		isl::val v = isl::manage(isl_mat_get_element_val(mat, mat_row, j));
		val_to_osl_int(v.get(), precision, &part->m[row][1 + j]);
	}
}

osl_relation_p basic_map_to_part(const isl::basic_map &bmap, int type, int precision) {
	isl_ctx *ctx = bmap.ctx().get();
	isl_basic_map *b = bmap.get();
	Mat eq(check(isl_basic_map_equalities_matrix(b, isl_dim_out, isl_dim_in, isl_dim_div, isl_dim_param, isl_dim_cst),
				 ctx, "isl_basic_map_equalities_matrix"));
	Mat ineq(
		check(isl_basic_map_inequalities_matrix(b, isl_dim_out, isl_dim_in, isl_dim_div, isl_dim_param, isl_dim_cst),
			  ctx, "isl_basic_map_inequalities_matrix"));
	const isl_size n_eq = isl_mat_rows(eq.get());
	const isl_size n_ineq = isl_mat_rows(ineq.get());
	const isl_size n_col = isl_mat_cols(eq.get());

	Relation part(osl_relation_pmalloc(precision, n_eq + n_ineq, n_col + 1));
	part->type = type;
	part->nb_output_dims = isl_basic_map_dim(b, isl_dim_out);
	part->nb_input_dims = isl_basic_map_dim(b, isl_dim_in);
	part->nb_local_dims = isl_basic_map_dim(b, isl_dim_div);
	part->nb_parameters = isl_basic_map_dim(b, isl_dim_param);
	for (isl_size i = 0; i < n_eq; ++i)
		fill_row(part.get(), i, true, eq.get(), i);
	for (isl_size i = 0; i < n_ineq; ++i)
		fill_row(part.get(), n_eq + i, false, ineq.get(), i);
	return part.release();
}

/** The one part of an empty relation: -1 >= 0. */
osl_relation_p empty_part(const isl::space &space, int type, int precision) {
	isl_space *s = space.get();
	const isl_size n_out = isl_space_dim(s, isl_dim_out);
	const isl_size n_in = isl_space_dim(s, isl_dim_in);
	const isl_size n_param = isl_space_dim(s, isl_dim_param);
	osl_relation_p part = osl_relation_pmalloc(precision, 1, 2 + n_out + n_in + n_param);
	part->type = type;
	part->nb_output_dims = n_out;
	part->nb_input_dims = n_in;
	part->nb_local_dims = 0;
	part->nb_parameters = n_param;
	osl_int_set_si(precision, &part->m[0][0], 1);
	osl_int_set_si(precision, &part->m[0][part->nb_columns - 1], -1);
	return part;
}

} // namespace

__isl_give isl_val *osl_int_to_val(isl_ctx *ctx, int precision, const osl_int_t &value) {
	long long small = 0;
	switch (precision) {
	case OSL_PRECISION_SP:
		return check(isl_val_int_from_si(ctx, value.sp), ctx, "isl_val_int_from_si");
	case OSL_PRECISION_DP:
		small = value.dp;
		break;
	case OSL_PRECISION_MP:
		if (osl_int_size_in_base_2(precision, value) > 62) {
			// Too big for a long long: go through its decimal form.
			std::string text(osl_int_size_in_base_10(precision, value) + 16, '\0');
			osl_int_sprint(text.data(), precision, value);
			return check(isl_val_read_from_str(ctx, text.c_str()), ctx, "isl_val_read_from_str");
		}
		small = osl_int_get_long_long(precision, value);
		break;
	default:
		throw ConversionError(std::format("unsupported osl precision {}", precision));
	}
	if (std::in_range<long>(small))
		return check(isl_val_int_from_si(ctx, static_cast<long>(small)), ctx, "isl_val_int_from_si");
	return check(isl_val_read_from_str(ctx, std::to_string(small).c_str()), ctx, "isl_val_read_from_str");
}

void val_to_osl_int(__isl_keep isl_val *value, int precision, osl_int_t *target) {
	if (value == nullptr)
		throw ConversionError("null isl value");
	if (isl_val_is_int(value) != isl_bool_true)
		throw ConversionError("isl value is not an integer");
	std::unique_ptr<char, decltype(&free)> text(isl_val_to_str(value), &free);
	if (!text)
		throw ConversionError("isl_val_to_str failed");
	const std::string_view digits(text.get());

	long long small = 0;
	auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), small);
	const bool is_small = ec == std::errc() && end == digits.data() + digits.size();

	switch (precision) {
	case OSL_PRECISION_SP:
		if (!is_small || !std::in_range<long>(small))
			throw ConversionError(std::format("{} does not fit in single precision", digits));
		osl_int_set_long(precision, target, static_cast<long>(small));
		return;
	case OSL_PRECISION_DP:
		if (!is_small)
			throw ConversionError(std::format("{} does not fit in double precision", digits));
		osl_int_set_long_long(precision, target, small);
		return;
	case OSL_PRECISION_MP:
		if (is_small && std::in_range<long>(small)) {
			osl_int_set_long(precision, target, static_cast<long>(small));
		} else if (osl_int_sscanf(text.get(), precision, target) != 1) {
			throw ConversionError(std::format("osl could not read {}", digits));
		}
		return;
	default:
		throw ConversionError(std::format("unsupported osl precision {}", precision));
	}
}

__isl_give isl_map *relation_to_map(const osl_relation *relation, __isl_take isl_space *space) {
	isl::space sp = isl::manage(space);
	if (sp.is_null())
		throw ConversionError("null isl space");
	if (relation == nullptr)
		throw ConversionError("missing relation");
	if (!is_supported_precision(relation->precision))
		throw ConversionError(std::format("unsupported osl precision {}", relation->precision));

	return guarded("relation", [&] {
		isl_space *s = sp.get();
		const isl_size n_out = isl_space_dim(s, isl_dim_out);
		const isl_size n_in = isl_space_dim(s, isl_dim_in);
		const isl_size n_param = isl_space_dim(s, isl_dim_param);

		isl::map result = isl::map::empty(sp);
		int index = 0;
		for (const osl_relation *part = relation; part != nullptr; part = part->next, ++index) {
			check_part(part, index, relation->precision, n_out, n_in, n_param);
			try {
				result = result.unite(part_to_basic_map(part, sp));
			} catch (const ConversionError &e) {
				throw ConversionError(std::format("relation part {}: {}", index, e.what()));
			}
		}
		return result.release();
	});
}

__isl_give isl_set *relation_to_set(const osl_relation *relation, __isl_take isl_space *space) {
	isl_ctx *ctx = isl_space_get_ctx(space);
	if (isl_space_is_set(space) != isl_bool_true) {
		isl_space_free(space);
		throw ConversionError("relation_to_set: not a set space");
	}
	isl_map *map = relation_to_map(relation, isl_space_from_range(space));
	return check(isl_map_range(map), ctx, "isl_map_range");
}

__isl_give isl_set *relation_to_params(const osl_relation *relation, __isl_take isl_space *space) {
	isl_ctx *ctx = isl_space_get_ctx(space);
	if (isl_space_is_params(space) != isl_bool_true) {
		isl_space_free(space);
		throw ConversionError("relation_to_params: not a parameter space");
	}
	isl_set *set = relation_to_set(relation, isl_space_set_from_params(space));
	return check(isl_set_params(set), ctx, "isl_set_params");
}

osl_relation_p map_to_relation(__isl_keep isl_map *map, int type, int precision) {
	if (map == nullptr)
		throw ConversionError("null isl map");
	if (!is_supported_precision(precision))
		throw ConversionError(std::format("unsupported osl precision {}", precision));

	return guarded("map", [&] {
		isl::map m = isl::manage_copy(map);
		std::vector<isl::basic_map> parts;
		m.foreach_basic_map([&](isl::basic_map b) { parts.push_back(std::move(b)); });
		if (parts.empty())
			return empty_part(m.space(), type, precision);

		Relation head;
		osl_relation_p tail = nullptr;
		for (const isl::basic_map &b : parts) {
			osl_relation_p part = basic_map_to_part(b, type, precision);
			if (!head)
				head.reset(part);
			else
				tail->next = part;
			tail = part;
		}
		return head.release();
	});
}

osl_relation_p set_to_relation(__isl_keep isl_set *set, int type, int precision) {
	if (set == nullptr)
		throw ConversionError("null isl set");
	isl_ctx *ctx = isl_set_get_ctx(set);
	isl::map map = isl::manage(check(isl_map_from_range(isl_set_copy(set)), ctx, "isl_map_from_range"));
	return map_to_relation(map.get(), type, precision);
}

osl_relation_p params_to_relation(__isl_keep isl_set *params, int type, int precision) {
	if (params == nullptr)
		throw ConversionError("null isl set");
	isl_ctx *ctx = isl_set_get_ctx(params);
	if (isl_set_is_params(params) != isl_bool_true)
		throw ConversionError("params_to_relation: not a parameter set");
	isl::set set = isl::manage(check(isl_set_from_params(isl_set_copy(params)), ctx, "isl_set_from_params"));
	return set_to_relation(set.get(), type, precision);
}

} // namespace pesto::ir::detail
