// OpenScop <-> isl conversion (pesto/ir/OslIsl.hpp): exact relations, errors, and round trips of
// every fixture, before and after Pluto.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <isl/ctx.h>
#include <isl/map.h>
#include <isl/schedule.h>
#include <isl/set.h>
#include <isl/union_map.h>
#include <isl/union_set.h>
#include <isl/val.h>

#include <osl/body.h>
#include <osl/extensions/arrays.h>
#include <osl/extensions/scatnames.h>
#include <osl/generic.h>
#include <osl/int.h>
#include <osl/macros.h>
#include <osl/relation.h>
#include <osl/relation_list.h>
#include <osl/scop.h>
#include <osl/statement.h>
#include <osl/strings.h>

#include "ir/osl_isl_relation.hpp"
#include <pesto/PlutoWrapper.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/ir/OslIsl.hpp>
#include <pesto/source.hpp>
#include <pesto/util/TemporaryDirectory.hpp>

namespace {

using pesto::ir::ConversionError;
using pesto::ir::IslScop;
namespace fs = std::filesystem;

/* ---- RAII ------------------------------------------------------------------------------------ */

struct CtxDeleter {
	void operator()(isl_ctx *ctx) const { isl_ctx_free(ctx); }
};
struct ScopDeleter {
	void operator()(osl_scop_p scop) const { osl_scop_free(scop); }
};
struct RelationDeleter {
	void operator()(osl_relation_p relation) const { osl_relation_free(relation); }
};
using Ctx = std::unique_ptr<isl_ctx, CtxDeleter>;
using Scop = std::unique_ptr<osl_scop, ScopDeleter>;
using Relation = std::unique_ptr<osl_relation, RelationDeleter>;

/* ---- Building OpenScop by hand --------------------------------------------------------------- */

using Rows = std::vector<std::vector<long long>>;

/** One part: rows of [e/i | out | in | local | param | cst]. */
osl_relation_p relation(int type, int n_out, int n_in, int n_local, int n_param, const Rows &rows,
						int precision = OSL_PRECISION_MP) {
	const int n_col = 2 + n_out + n_in + n_local + n_param;
	osl_relation_p rel = osl_relation_pmalloc(precision, (int)rows.size(), n_col);
	rel->type = type;
	rel->nb_output_dims = n_out;
	rel->nb_input_dims = n_in;
	rel->nb_local_dims = n_local;
	rel->nb_parameters = n_param;
	for (std::size_t i = 0; i < rows.size(); ++i) {
		EXPECT_EQ((int)rows[i].size(), n_col) << "row " << i;
		for (int j = 0; j < n_col && j < (int)rows[i].size(); ++j)
			osl_int_set_long_long(precision, &rel->m[i][j], rows[i][j]);
	}
	return rel;
}

/** `first` with `second` appended to its union. */
osl_relation_p unite(osl_relation_p first, osl_relation_p second) {
	osl_relation_p last = first;
	while (last->next != nullptr)
		last = last->next;
	last->next = second;
	return first;
}

osl_strings_p strings(const std::vector<std::string> &values) {
	osl_strings_p s = osl_strings_malloc();
	for (const std::string &v : values)
		osl_strings_add(s, v.c_str());
	return s;
}

struct Statement {
	osl_relation_p domain;
	osl_relation_p scattering;
	std::vector<osl_relation_p> accesses;
	std::vector<std::string> iterators;
};

/** A scop with `params`, a context over them, `statements`, and an arrays extension. */
osl_scop_p make_scop(const std::vector<std::string> &params, osl_relation_p context, std::vector<Statement> statements,
					 const std::vector<std::pair<int, std::string>> &arrays) {
	osl_scop_p scop = osl_scop_malloc();
	scop->version = 1;
	scop->language = strdup("C");
	scop->context = context;
	if (!params.empty())
		scop->parameters = osl_generic_shell(strings(params), osl_strings_interface());
	for (Statement &s : statements) {
		osl_statement_p stmt = osl_statement_malloc();
		stmt->domain = s.domain;
		stmt->scattering = s.scattering;
		for (osl_relation_p a : s.accesses) {
			osl_relation_list_p node = osl_relation_list_malloc();
			node->elt = a;
			osl_relation_list_add(&stmt->access, node);
		}
		osl_body_p body = osl_body_malloc();
		body->iterators = strings(s.iterators);
		body->expression = strings({"x = 0;"});
		osl_generic_add(&stmt->extension, osl_generic_shell(body, osl_body_interface()));
		osl_statement_add(&scop->statement, stmt);
	}
	if (!arrays.empty()) {
		osl_arrays_p a = osl_arrays_malloc();
		a->nb_names = (int)arrays.size();
		a->id = static_cast<int *>(malloc(arrays.size() * sizeof(int)));
		a->names = static_cast<char **>(malloc(arrays.size() * sizeof(char *)));
		for (std::size_t i = 0; i < arrays.size(); ++i) {
			a->id[i] = arrays[i].first;
			a->names[i] = strdup(arrays[i].second.c_str());
		}
		osl_generic_add(&scop->extension, osl_generic_shell(a, osl_arrays_interface()));
	}
	return scop;
}

osl_relation_p universe_context(int n_param) { return relation(OSL_TYPE_CONTEXT, 0, 0, 0, n_param, {}); }

/** One statement over [i] with 0 <= i < N, scattering [0, i, 0], and `accesses`. */
osl_scop_p one_loop_scop(std::vector<osl_relation_p> accesses, const std::vector<std::pair<int, std::string>> &arrays) {
	Statement s{
		.domain = relation(OSL_TYPE_DOMAIN, 1, 0, 0, 1, {{1, 1, 0, 0}, {1, -1, 1, -1}}),
		.scattering = relation(OSL_TYPE_SCATTERING, 3, 1, 0, 1,
							   {{0, -1, 0, 0, 0, 0, 0}, {0, 0, -1, 0, 1, 0, 0}, {0, 0, 0, -1, 0, 0, 0}}),
		.accesses = std::move(accesses),
		.iterators = {"i"},
	};
	return make_scop({"N"}, universe_context(1), {s}, arrays);
}

/* ---- isl comparisons ------------------------------------------------------------------------- */

std::string to_string(isl_set *set) {
	char *s = isl_set_to_str(set);
	std::string r = s ? s : "(null)";
	free(s);
	return r;
}
std::string to_string(isl_map *map) {
	char *s = isl_map_to_str(map);
	std::string r = s ? s : "(null)";
	free(s);
	return r;
}
std::string to_string(isl_union_map *map) {
	char *s = isl_union_map_to_str(map);
	std::string r = s ? s : "(null)";
	free(s);
	return r;
}

/** Takes `actual`. */
::testing::AssertionResult set_is(isl_set *actual, const char *expected) {
	isl_set *e = isl_set_read_from_str(isl_set_get_ctx(actual), expected);
	const bool ok = e != nullptr && isl_set_is_equal(actual, e) == isl_bool_true;
	auto result = ok ? ::testing::AssertionSuccess()
					 : ::testing::AssertionFailure() << "got " << to_string(actual) << ", expected " << expected;
	isl_set_free(e);
	isl_set_free(actual);
	return result;
}

/** Takes `actual`. */
::testing::AssertionResult map_is(isl_map *actual, const char *expected) {
	isl_map *e = isl_map_read_from_str(isl_map_get_ctx(actual), expected);
	const bool ok = e != nullptr && isl_map_is_equal(actual, e) == isl_bool_true;
	auto result = ok ? ::testing::AssertionSuccess()
					 : ::testing::AssertionFailure() << "got " << to_string(actual) << ", expected " << expected;
	isl_map_free(e);
	isl_map_free(actual);
	return result;
}

/** Takes `actual`. */
::testing::AssertionResult union_map_is(isl_union_map *actual, const char *expected) {
	isl_union_map *e = isl_union_map_read_from_str(isl_union_map_get_ctx(actual), expected);
	const bool ok = e != nullptr && isl_union_map_is_equal(actual, e) == isl_bool_true;
	auto result = ok ? ::testing::AssertionSuccess()
					 : ::testing::AssertionFailure() << "got " << to_string(actual) << ", expected " << expected;
	isl_union_map_free(e);
	isl_union_map_free(actual);
	return result;
}

bool same_set(isl_set *a, isl_set *b) {
	const bool ok = isl_set_is_equal(a, b) == isl_bool_true;
	isl_set_free(a);
	isl_set_free(b);
	return ok;
}
bool same_map(isl_map *a, isl_map *b) {
	const bool ok = isl_map_is_equal(a, b) == isl_bool_true;
	isl_map_free(a);
	isl_map_free(b);
	return ok;
}

class OslIsl : public ::testing::Test {
  protected:
	Ctx ctx_{isl_ctx_alloc()};
	isl_ctx *ctx() { return ctx_.get(); }
};

/* ---- Statement names ------------------------------------------------------------------------- */

TEST(OslIslNames, StatementNamesRoundTrip) {
	EXPECT_EQ(pesto::ir::statement_name(0), "S_0");
	EXPECT_EQ(pesto::ir::statement_name(12), "S_12");
	EXPECT_EQ(pesto::ir::parse_statement_name("S_12"), 12u);
	EXPECT_EQ(pesto::ir::parse_statement_name("S_0"), 0u);
	for (const char *bad : {"S_", "S_01", "S_1x", "T_1", "S_-1", "s_1", "", "S_ 1"})
		EXPECT_FALSE(pesto::ir::parse_statement_name(bad).has_value()) << bad;
}

/* ---- osl -> isl ------------------------------------------------------------------------------ */

TEST_F(OslIsl, DomainWithInequalitiesAndParameters) {
	// 0 <= i < N, 0 <= j <= i, under the context N >= 1.
	Statement s{
		.domain = relation(OSL_TYPE_DOMAIN, 2, 0, 0, 1,
						   {{1, 1, 0, 0, 0}, {1, -1, 0, 1, -1}, {1, 0, 1, 0, 0}, {1, 1, -1, 0, 0}}),
		.scattering = relation(OSL_TYPE_SCATTERING, 2, 2, 0, 1, {{0, -1, 0, 1, 0, 0, 0}, {0, 0, -1, 0, 1, 0, 0}}),
		.accesses = {},
		.iterators = {"i", "j"},
	};
	Scop scop(make_scop({"N"}, relation(OSL_TYPE_CONTEXT, 0, 0, 0, 1, {{1, 1, -1}}), {s}, {}));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());

	ASSERT_EQ(isl.statement_count(), 1u);
	EXPECT_TRUE(set_is(isl.context(), "[N] -> { : N >= 1 }"));
	EXPECT_TRUE(set_is(isl.domain(0), "[N] -> { S_0[i, j] : 0 <= i < N and 0 <= j <= i }"));
	EXPECT_TRUE(map_is(isl.scattering(0), "[N] -> { S_0[i, j] -> [i, j] }"));
	// domains() is within the context, domain() is not.
	isl_union_set *all = isl.domains();
	isl_union_set *expected = isl_union_set_read_from_str(ctx(), "[N] -> { S_0[i, j] : N >= 1 and 0 <= j <= i < N }");
	EXPECT_EQ(isl_union_set_is_equal(all, expected), isl_bool_true);
	isl_union_set_free(all);
	isl_union_set_free(expected);
	// The iterator names of the body name the dims.
	isl_set *d = isl.domain(0);
	EXPECT_STREQ(isl_set_get_dim_name(d, isl_dim_set, 1), "j");
	EXPECT_STREQ(isl_set_get_dim_name(d, isl_dim_param, 0), "N");
	isl_set_free(d);
}

TEST_F(OslIsl, ScatteringEqualitiesInAnyRowOrderAndCombined) {
	// Rows out of dim order, and c1 defined through c2: c3 = 0, c1 - c2 = 0, c2 = i.
	Statement s{
		.domain = relation(OSL_TYPE_DOMAIN, 1, 0, 0, 1, {{1, 1, 0, 0}, {1, -1, 1, -1}}),
		.scattering = relation(OSL_TYPE_SCATTERING, 3, 1, 0, 1,
							   {{0, 0, 0, 1, 0, 0, 0}, {0, 1, -1, 0, 0, 0, 0}, {0, 0, 1, 0, -1, 0, 0}}),
		.accesses = {},
		.iterators = {"i"},
	};
	Scop scop(make_scop({"N"}, universe_context(1), {s}, {}));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
	EXPECT_TRUE(map_is(isl.scattering(0), "[N] -> { S_0[i] -> [i, i, 0] }"));
}

TEST_F(OslIsl, TiledScatteringWithInequalitiesAndLocals) {
	// [t, p] with 32t <= i <= 32t + 31, p = i, and a local e with t = 2e (even tiles only).
	Statement s{
		.domain = relation(OSL_TYPE_DOMAIN, 1, 0, 0, 1, {{1, 1, 0, 0}, {1, -1, 1, -1}}),
		.scattering = relation(
			OSL_TYPE_SCATTERING, 2, 1, 1, 1,
			{{1, -32, 0, 1, 0, 0, 0}, {1, 32, 0, -1, 0, 0, 31}, {0, 0, -1, 1, 0, 0, 0}, {0, 1, 0, 0, -2, 0, 0}}),
		.accesses = {},
		.iterators = {"i"},
	};
	Scop scop(make_scop({"N"}, universe_context(1), {s}, {}));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
	EXPECT_TRUE(map_is(isl.scattering(0), "[N] -> { S_0[i] -> [t, i] : 32t <= i <= 32t + 31 and t mod 2 = 0 }"));
}

TEST_F(OslIsl, LocalDimsInDomains) {
	// 0 <= i <= N, i = 2e.
	Statement s{
		.domain = relation(OSL_TYPE_DOMAIN, 1, 0, 1, 1, {{1, 1, 0, 0, 0}, {1, -1, 0, 1, 0}, {0, 1, -2, 0, 0}}),
		.scattering = relation(OSL_TYPE_SCATTERING, 1, 1, 0, 1, {{0, -1, 1, 0, 0}}),
		.accesses = {},
		.iterators = {"i"},
	};
	Scop scop(make_scop({"N"}, universe_context(1), {s}, {}));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
	EXPECT_TRUE(set_is(isl.domain(0), "[N] -> { S_0[i] : 0 <= i <= N and i mod 2 = 0 }"));
}

TEST_F(OslIsl, UnionDomainsKeepEveryPart) {
	// 0 <= i <= 3, or 10 <= i <= 12 with i = 3e + 1: the parts have different local counts.
	osl_relation_p domain =
		unite(relation(OSL_TYPE_DOMAIN, 1, 0, 0, 0, {{1, 1, 0}, {1, -1, 3}}),
			  relation(OSL_TYPE_DOMAIN, 1, 0, 1, 0, {{1, 1, 0, -10}, {1, -1, 0, 12}, {0, 1, -3, -1}}));
	Statement s{
		.domain = domain,
		.scattering = relation(OSL_TYPE_SCATTERING, 1, 1, 0, 0, {{0, -1, 1, 0}}),
		.accesses = {},
		.iterators = {"i"},
	};
	Scop scop(make_scop({}, universe_context(0), {s}, {}));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
	EXPECT_TRUE(set_is(isl.domain(0), "{ S_0[i] : 0 <= i <= 3 or i = 10 }"));
}

TEST_F(OslIsl, ZeroDimensionalStatementAndScalarAccess) {
	// x = 0; outside any loop: no iterators, scattering [0], a scalar write.
	Statement s{
		.domain = relation(OSL_TYPE_DOMAIN, 0, 0, 0, 1, {}),
		.scattering = relation(OSL_TYPE_SCATTERING, 1, 0, 0, 1, {{0, -1, 0, 0}}),
		.accesses = {relation(OSL_TYPE_WRITE, 1, 0, 0, 1, {{0, -1, 0, 7}})},
		.iterators = {},
	};
	Scop scop(make_scop({"N"}, universe_context(1), {s}, {{7, "x"}}));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
	EXPECT_TRUE(set_is(isl.domain(0), "[N] -> { S_0[] }"));
	EXPECT_TRUE(map_is(isl.scattering(0), "[N] -> { S_0[] -> [0] }"));
	ASSERT_EQ(isl.access_count(0), 1u);
	EXPECT_EQ(isl.access_type(0, 0), OSL_TYPE_WRITE);
	EXPECT_TRUE(map_is(isl.access(0, 0), "[N] -> { S_0[] -> x[] }"));
}

TEST_F(OslIsl, AccessesKeepTheirInequalities) {
	// A read of A[k] for i <= k <= i + 1: the range is part of the access.
	osl_relation_p read =
		relation(OSL_TYPE_READ, 2, 1, 0, 1, {{0, -1, 0, 0, 0, 1}, {1, 0, 1, -1, 0, 0}, {1, 0, -1, 1, 0, 1}});
	Scop scop(one_loop_scop({read}, {{1, "A"}}));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
	EXPECT_TRUE(map_is(isl.access(0, 0), "[N] -> { S_0[i] -> A[k] : i <= k <= i + 1 }"));
	// reads() restricts it to the domain.
	EXPECT_TRUE(union_map_is(isl.reads(), "[N] -> { S_0[i] -> A[k] : 0 <= i < N and i <= k <= i + 1 }"));
}

TEST_F(OslIsl, ArrayIdsAreLookedUpNotIndexed) {
	// Sparse ids, listed out of order: id 5 is B, id 2 is A.
	osl_relation_p write = relation(OSL_TYPE_WRITE, 2, 1, 0, 1, {{0, -1, 0, 0, 0, 5}, {0, 0, -1, 1, 0, 0}});
	osl_relation_p read = relation(OSL_TYPE_READ, 2, 1, 0, 1, {{0, 0, -1, 1, 0, -1}, {0, -1, 0, 0, 0, 2}});
	Scop scop(one_loop_scop({write, read}, {{5, "B"}, {2, "A"}}));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
	EXPECT_TRUE(map_is(isl.access(0, 0), "[N] -> { S_0[i] -> B[i] }"));
	EXPECT_TRUE(map_is(isl.access(0, 1), "[N] -> { S_0[i] -> A[i - 1] }"));
	EXPECT_EQ(isl.array_name(5), "B");
	EXPECT_EQ(isl.array_id("A"), 2);
	EXPECT_FALSE(isl.array_id("C").has_value());
	EXPECT_TRUE(union_map_is(isl.writes(), "[N] -> { S_0[i] -> B[i] : 0 <= i < N }"));
	EXPECT_TRUE(union_map_is(isl.may_writes(), "[N] -> { }"));
}

TEST_F(OslIsl, AccessTypesAndOrderAreKept) {
	osl_relation_p r1 = relation(OSL_TYPE_READ, 2, 1, 0, 1, {{0, -1, 0, 0, 0, 1}, {0, 0, -1, 1, 0, 0}});
	osl_relation_p w = relation(OSL_TYPE_WRITE, 2, 1, 0, 1, {{0, -1, 0, 0, 0, 1}, {0, 0, -1, 1, 0, 0}});
	osl_relation_p r2 = relation(OSL_TYPE_READ, 2, 1, 0, 1, {{0, -1, 0, 0, 0, 1}, {0, 0, -1, 1, 0, 1}});
	osl_relation_p mw = relation(OSL_TYPE_MAY_WRITE, 2, 1, 0, 1, {{0, -1, 0, 0, 0, 1}, {0, 0, -1, 0, 0, 0}});
	Scop scop(one_loop_scop({r1, w, r2, mw}, {{1, "A"}}));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
	ASSERT_EQ(isl.access_count(0), 4u);
	EXPECT_EQ(isl.access_type(0, 0), OSL_TYPE_READ);
	EXPECT_EQ(isl.access_type(0, 1), OSL_TYPE_WRITE);
	EXPECT_EQ(isl.access_type(0, 2), OSL_TYPE_READ);
	EXPECT_EQ(isl.access_type(0, 3), OSL_TYPE_MAY_WRITE);
	// Two reads of the same array stay two accesses.
	EXPECT_TRUE(map_is(isl.access(0, 0), "[N] -> { S_0[i] -> A[i] }"));
	EXPECT_TRUE(map_is(isl.access(0, 2), "[N] -> { S_0[i] -> A[i + 1] }"));
	EXPECT_TRUE(map_is(isl.access(0, 3), "[N] -> { S_0[i] -> A[0] }"));
}

TEST_F(OslIsl, CoefficientsBeyondThirtyTwoBits) {
	for (int precision : {OSL_PRECISION_DP, OSL_PRECISION_MP}) {
		SCOPED_TRACE(precision);
		// 0 <= i <= 3000000000, i >= -5000000000 * N.
		Statement s{
			.domain = relation(OSL_TYPE_DOMAIN, 1, 0, 0, 1,
							   {{1, 1, 0, 0}, {1, -1, 0, 3000000000LL}, {1, 1, 5000000000LL, 0}}, precision),
			.scattering = relation(OSL_TYPE_SCATTERING, 1, 1, 0, 1, {{0, -1, 1, 0, 0}}, precision),
			.accesses = {},
			.iterators = {"i"},
		};
		Scop scop(make_scop({"N"}, relation(OSL_TYPE_CONTEXT, 0, 0, 0, 1, {}, precision), {s}, {}));
		IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
		EXPECT_TRUE(set_is(isl.domain(0), "[N] -> { S_0[i] : 0 <= i <= 3000000000 and i >= -5000000000N }"));
	}
}

TEST_F(OslIsl, MultiPrecisionBeyondSixtyFourBits) {
	// i <= 2^70, in an MP relation.
	osl_relation_p domain = relation(OSL_TYPE_DOMAIN, 1, 0, 0, 0, {{1, 1, 0}, {1, -1, 0}});
	ASSERT_EQ(osl_int_sscanf("1180591620717411303424", OSL_PRECISION_MP, &domain->m[1][2]), 1);
	Statement s{
		.domain = domain,
		.scattering = relation(OSL_TYPE_SCATTERING, 1, 1, 0, 0, {{0, -1, 1, 0}}),
		.accesses = {},
		.iterators = {"i"},
	};
	Scop scop(make_scop({}, universe_context(0), {s}, {}));
	Scop copy(osl_scop_clone(scop.get()));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
	EXPECT_TRUE(set_is(isl.domain(0), "{ S_0[i] : 0 <= i <= 1180591620717411303424 }"));

	// And back: the big value is written exactly.
	pesto::ir::to_osl(isl, copy.get());
	IslScop again = pesto::ir::to_isl(ctx(), copy.get());
	EXPECT_TRUE(set_is(again.domain(0), "{ S_0[i] : 0 <= i <= 1180591620717411303424 }"));
}

/* ---- Relation layer -------------------------------------------------------------------------- */

TEST_F(OslIsl, ValuesConvertExactlyAndOverflowThrows) {
	for (const char *text : {"0", "-1", "2147483648", "-9223372036854775808", "9223372036854775807",
							 "1180591620717411303424", "-1180591620717411303424"}) {
		SCOPED_TRACE(text);
		isl_val *v = isl_val_read_from_str(ctx(), text);
		osl_int_t mp;
		osl_int_init(OSL_PRECISION_MP, &mp);
		pesto::ir::detail::val_to_osl_int(v, OSL_PRECISION_MP, &mp);
		isl_val *back = pesto::ir::detail::osl_int_to_val(ctx(), OSL_PRECISION_MP, mp);
		EXPECT_EQ(isl_val_eq(v, back), isl_bool_true);
		isl_val_free(back);
		osl_int_clear(OSL_PRECISION_MP, &mp);
		isl_val_free(v);
	}

	isl_val *huge = isl_val_read_from_str(ctx(), "1180591620717411303424");
	for (int precision : {OSL_PRECISION_SP, OSL_PRECISION_DP}) {
		osl_int_t target;
		osl_int_init(precision, &target);
		EXPECT_THROW(pesto::ir::detail::val_to_osl_int(huge, precision, &target), ConversionError);
		osl_int_clear(precision, &target);
	}
	isl_val *half = isl_val_read_from_str(ctx(), "1/2");
	osl_int_t target;
	osl_int_init(OSL_PRECISION_DP, &target);
	EXPECT_THROW(pesto::ir::detail::val_to_osl_int(half, OSL_PRECISION_DP, &target), ConversionError);
	isl_val_free(half);
	isl_val_free(huge);
}

/** `text` through map_to_relation and back. */
void expect_map_round_trip(isl_ctx *ctx, const char *text) {
	SCOPED_TRACE(text);
	isl_map *map = isl_map_read_from_str(ctx, text);
	ASSERT_NE(map, nullptr);
	Relation rel(pesto::ir::detail::map_to_relation(map, OSL_TYPE_SCATTERING, OSL_PRECISION_MP));
	ASSERT_NE(rel, nullptr);
	EXPECT_EQ(rel->nb_input_dims, isl_map_dim(map, isl_dim_in));
	EXPECT_EQ(rel->nb_output_dims, isl_map_dim(map, isl_dim_out));
	EXPECT_EQ(rel->nb_parameters, isl_map_dim(map, isl_dim_param));
	isl_map *back = pesto::ir::detail::relation_to_map(rel.get(), isl_map_get_space(map));
	EXPECT_TRUE(map_is(back, text));
	isl_map_free(map);
}

TEST_F(OslIsl, MapsWithDivsUnionsAndParametersRoundTrip) {
	expect_map_round_trip(ctx(), "{ S_0[i] -> [floor(i/3), i mod 3] }");
	expect_map_round_trip(ctx(), "{ S_0[i] -> [i] : i mod 3 <= 1 and 0 <= i <= 10 }");
	expect_map_round_trip(ctx(), "[N] -> { S_0[i] -> [i] : (i + N) mod 5 = 2 and floor(i/7) <= 3 + floor(N/4) }");
	expect_map_round_trip(ctx(), "{ S_0[i] -> [floor((i + floor(i/2))/5)] }");
	expect_map_round_trip(ctx(), "{ S_0[i] -> [0, i] : i < 5; S_0[i] -> [1, i] : i >= 5 }");
	expect_map_round_trip(ctx(), "[N, M] -> { S_0[i, j] -> [i + j, -j] : 0 <= i < N and 0 <= j < M }");
	expect_map_round_trip(ctx(), "{ S_0[i] -> [i] : 1 = 0 }");
	expect_map_round_trip(ctx(), "{ S_0[i] -> [o] }");
}

TEST_F(OslIsl, EmptyMapGivesOneInfeasiblePart) {
	isl_map *empty = isl_map_read_from_str(ctx(), "[N] -> { S_0[i] -> [j] : 1 = 0 }");
	Relation rel(pesto::ir::detail::map_to_relation(empty, OSL_TYPE_SCATTERING, OSL_PRECISION_MP));
	EXPECT_EQ(rel->next, nullptr);
	EXPECT_EQ(rel->nb_rows, 1);
	isl_map_free(empty);
}

/* ---- Errors ---------------------------------------------------------------------------------- */

TEST_F(OslIsl, MalformedRelationsThrow) {
	{
		SCOPED_TRACE("columns do not match the dims");
		Scop scop(one_loop_scop({}, {}));
		scop->statement->domain->nb_local_dims = 1;
		EXPECT_THROW(pesto::ir::to_isl(ctx(), scop.get()), ConversionError);
	}
	{
		SCOPED_TRACE("scattering input dims are not the iterators");
		Scop scop(one_loop_scop({}, {}));
		scop->statement->scattering->nb_input_dims = 2;
		scop->statement->scattering->nb_output_dims = 2;
		EXPECT_THROW(pesto::ir::to_isl(ctx(), scop.get()), ConversionError);
	}
	{
		SCOPED_TRACE("parameter count differs from the context");
		Scop scop(one_loop_scop({}, {}));
		osl_relation_free(scop->statement->domain);
		scop->statement->domain = relation(OSL_TYPE_DOMAIN, 1, 0, 0, 0, {{1, 1, 0}});
		EXPECT_THROW(pesto::ir::to_isl(ctx(), scop.get()), ConversionError);
	}
	{
		SCOPED_TRACE("array id not fixed");
		osl_relation_p read = relation(OSL_TYPE_READ, 2, 1, 0, 1, {{1, -1, 0, 0, 0, 1}, {0, 0, -1, 1, 0, 0}});
		Scop scop(one_loop_scop({read}, {{1, "A"}}));
		EXPECT_THROW(pesto::ir::to_isl(ctx(), scop.get()), ConversionError);
	}
	{
		SCOPED_TRACE("array id not in the arrays extension");
		osl_relation_p read = relation(OSL_TYPE_READ, 2, 1, 0, 1, {{0, -1, 0, 0, 0, 3}, {0, 0, -1, 1, 0, 0}});
		Scop scop(one_loop_scop({read}, {{1, "A"}}));
		EXPECT_THROW(pesto::ir::to_isl(ctx(), scop.get()), ConversionError);
	}
	{
		SCOPED_TRACE("e/i column neither 0 nor 1");
		Scop scop(one_loop_scop({}, {}));
		osl_int_set_si(scop->statement->domain->precision, &scop->statement->domain->m[0][0], 2);
		EXPECT_THROW(pesto::ir::to_isl(ctx(), scop.get()), ConversionError);
	}
	{
		SCOPED_TRACE("relation that is not an access");
		Scop scop(one_loop_scop({relation(OSL_TYPE_DOMAIN, 2, 1, 0, 1, {{0, -1, 0, 0, 0, 1}})}, {{1, "A"}}));
		EXPECT_THROW(pesto::ir::to_isl(ctx(), scop.get()), ConversionError);
	}
	{
		SCOPED_TRACE("message names the statement and the relation");
		Scop scop(one_loop_scop({}, {}));
		scop->statement->scattering->nb_local_dims = 3;
		try {
			(void)pesto::ir::to_isl(ctx(), scop.get());
			ADD_FAILURE() << "no exception";
		} catch (const ConversionError &e) {
			EXPECT_NE(std::string(e.what()).find("S_0 scattering"), std::string::npos) << e.what();
		}
	}
}

TEST_F(OslIsl, ApplyScheduleRejectsMismatchesAndLeavesTheScop) {
	Scop scop(one_loop_scop({}, {}));
	Scop before(osl_scop_clone(scop.get()));
	auto apply = [&](const char *text) {
		isl_union_map *schedule = isl_union_map_read_from_str(ctx(), text);
		EXPECT_NE(schedule, nullptr) << text;
		EXPECT_THROW(pesto::ir::apply_schedule(scop.get(), schedule), ConversionError) << text;
		isl_union_map_free(schedule);
		EXPECT_TRUE(osl_scop_equal(scop.get(), before.get())) << text;
	};
	apply("[N] -> { }");								 // S_0 missing
	apply("[N] -> { S_0[i] -> [i]; S_1[i] -> [i] }");	 // no S_1
	apply("[N] -> { T[i] -> [i] }");					 // not a statement name
	apply("[N] -> { S_0[i, j] -> [i] }");				 // wrong iterator count
	apply("[N] -> { S_0[i] -> [i]; S_0[i, j] -> [j] }"); // two maps for S_0
	apply("[N, M] -> { S_0[i] -> [i + M] }");			 // unknown parameter
}

TEST_F(OslIsl, ToOslRejectsAnotherScop) {
	Scop scop(one_loop_scop({}, {}));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
	Statement extra{
		.domain = relation(OSL_TYPE_DOMAIN, 1, 0, 0, 1, {{1, 1, 0, 0}}),
		.scattering = relation(OSL_TYPE_SCATTERING, 1, 1, 0, 1, {{0, -1, 1, 0, 0}}),
		.accesses = {},
		.iterators = {"i"},
	};
	Statement first{
		.domain = relation(OSL_TYPE_DOMAIN, 1, 0, 0, 1, {{1, 1, 0, 0}}),
		.scattering = relation(OSL_TYPE_SCATTERING, 1, 1, 0, 1, {{0, -1, 1, 0, 0}}),
		.accesses = {},
		.iterators = {"i"},
	};
	Scop two(make_scop({"N"}, universe_context(1), {first, extra}, {}));
	Scop before(osl_scop_clone(two.get()));
	EXPECT_THROW(pesto::ir::to_osl(isl, two.get()), ConversionError);
	EXPECT_TRUE(osl_scop_equal(two.get(), before.get()));
}

TEST_F(OslIsl, SettersCheckTheSpace) {
	osl_relation_p read = relation(OSL_TYPE_READ, 2, 1, 0, 1, {{0, -1, 0, 0, 0, 1}, {0, 0, -1, 1, 0, 0}});
	Scop scop(one_loop_scop({read}, {{1, "A"}}));
	IslScop isl = pesto::ir::to_isl(ctx(), scop.get());

	EXPECT_THROW(isl.set_domain(0, isl_set_read_from_str(ctx(), "[N] -> { S_1[i] }")), ConversionError);
	EXPECT_THROW(isl.set_domain(0, isl_set_read_from_str(ctx(), "[N] -> { S_0[i, j] }")), ConversionError);
	EXPECT_THROW(isl.set_domain(0, isl_set_read_from_str(ctx(), "[N, M] -> { S_0[i] : i < M }")), ConversionError);
	EXPECT_THROW(isl.set_scattering(0, isl_map_read_from_str(ctx(), "[N] -> { S_1[i] -> [i] }")), ConversionError);
	EXPECT_THROW(isl.set_access(0, 0, isl_map_read_from_str(ctx(), "[N] -> { S_0[i] -> B[i] }")), ConversionError);
	EXPECT_THROW(isl.set_context(isl_set_read_from_str(ctx(), "[N] -> { S_0[i] }")), ConversionError);
	EXPECT_THROW((void)isl.domain(1), std::out_of_range);
	EXPECT_THROW((void)isl.access(0, 1), std::out_of_range);

	// Parameters may come in another order or be missing: they are aligned.
	isl.set_domain(0, isl_set_read_from_str(ctx(), "{ S_0[i] : 0 <= i < 10 }"));
	isl.set_scattering(0, isl_map_read_from_str(ctx(), "[N] -> { S_0[i] -> [floor(i/4), i, 0] }"));
	isl.set_access(0, 0, isl_map_read_from_str(ctx(), "[N] -> { S_0[i] -> A[N - i] }"));
	isl.set_context(isl_set_read_from_str(ctx(), "[N] -> { : N >= 10 }"));

	pesto::ir::to_osl(isl, scop.get());
	IslScop again = pesto::ir::to_isl(ctx(), scop.get());
	EXPECT_TRUE(set_is(again.domain(0), "[N] -> { S_0[i] : 0 <= i < 10 }"));
	EXPECT_TRUE(map_is(again.scattering(0), "[N] -> { S_0[i] -> [floor(i/4), i, 0] }"));
	EXPECT_TRUE(map_is(again.access(0, 0), "[N] -> { S_0[i] -> A[N - i] }"));
	EXPECT_TRUE(set_is(again.context(), "[N] -> { : N >= 10 }"));
	EXPECT_EQ(scop->statement->access->elt->type, OSL_TYPE_READ);
}

/* ---- apply_schedule -------------------------------------------------------------------------- */

TEST_F(OslIsl, ApplyScheduleRewritesScatteringsAndScatnames) {
	Scop scop(one_loop_scop({}, {}));
	osl_scatnames_p scatnames = osl_scatnames_malloc();
	scatnames->names = strings({"a", "b", "c"});
	osl_generic_add(&scop->extension, osl_generic_shell(scatnames, osl_scatnames_interface()));

	{
		SCOPED_TRACE("same dim count: the names stay");
		isl_union_map *schedule = isl_union_map_read_from_str(ctx(), "[N] -> { S_0[i] -> [1, N - i, 0] }");
		pesto::ir::apply_schedule(scop.get(), schedule);
		isl_union_map_free(schedule);
		IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
		EXPECT_TRUE(map_is(isl.scattering(0), "[N] -> { S_0[i] -> [1, N - i, 0] }"));
		auto *names = static_cast<osl_scatnames_p>(osl_generic_lookup(scop->extension, OSL_URI_SCATNAMES));
		ASSERT_NE(names, nullptr);
		EXPECT_STREQ(names->names->string[0], "a");
	}
	{
		SCOPED_TRACE("more dims: names generated for all of them");
		isl_schedule *schedule = isl_schedule_read_from_str(
			ctx(), "{ domain: \"[N] -> { S_0[i] : 0 <= i < N }\", child: { schedule: \"[N] -> [{ S_0[i] -> "
				   "[(floor(i/32))] }, { S_0[i] -> [(i)] }]\" } }");
		ASSERT_NE(schedule, nullptr);
		pesto::ir::apply_schedule(scop.get(), schedule);
		isl_schedule_free(schedule);
		EXPECT_EQ(scop->statement->scattering->nb_output_dims, 2);
		IslScop isl = pesto::ir::to_isl(ctx(), scop.get());
		EXPECT_TRUE(map_is(isl.scattering(0), "[N] -> { S_0[i] -> [floor(i/32), i] }"));
		auto *names = static_cast<osl_scatnames_p>(osl_generic_lookup(scop->extension, OSL_URI_SCATNAMES));
		ASSERT_NE(names, nullptr);
		EXPECT_EQ(osl_strings_size(names->names), 2u);
	}
}

/* ---- Round trips ----------------------------------------------------------------------------- */

/** Every relation of `a` and `b` describes the same set, and their osl shapes are the same. */
void expect_same_scop(isl_ctx *ctx, const osl_scop *a, const osl_scop *b) {
	IslScop ia = pesto::ir::to_isl(ctx, a);
	IslScop ib = pesto::ir::to_isl(ctx, b);
	ASSERT_EQ(ia.statement_count(), ib.statement_count());
	EXPECT_TRUE(same_set(ia.context(), ib.context()));

	EXPECT_EQ(a->context->nb_parameters, b->context->nb_parameters);
	EXPECT_TRUE(osl_generic_equal(a->parameters, b->parameters));
	EXPECT_TRUE(osl_generic_equal(a->extension, b->extension));

	const osl_statement *sa = a->statement;
	const osl_statement *sb = b->statement;
	for (std::size_t i = 0; i < ia.statement_count(); ++i, sa = sa->next, sb = sb->next) {
		SCOPED_TRACE(pesto::ir::statement_name(i));
		EXPECT_TRUE(same_set(ia.domain(i), ib.domain(i)));
		EXPECT_TRUE(same_map(ia.scattering(i), ib.scattering(i)));
		ASSERT_EQ(ia.access_count(i), ib.access_count(i));
		for (std::size_t k = 0; k < ia.access_count(i); ++k) {
			EXPECT_EQ(ia.access_type(i, k), ib.access_type(i, k)) << "access " << k;
			EXPECT_TRUE(same_map(ia.access(i, k), ib.access(i, k))) << "access " << k;
		}
		// Shapes, in OpenScop terms.
		EXPECT_EQ(sa->domain->nb_output_dims, sb->domain->nb_output_dims);
		EXPECT_EQ(sa->scattering->nb_output_dims, sb->scattering->nb_output_dims);
		EXPECT_EQ(sa->scattering->nb_input_dims, sb->scattering->nb_input_dims);
		const osl_relation_list *la = sa->access;
		const osl_relation_list *lb = sb->access;
		for (; la != nullptr && lb != nullptr; la = la->next, lb = lb->next) {
			EXPECT_EQ(la->elt->type, lb->elt->type);
			EXPECT_EQ(la->elt->nb_output_dims, lb->elt->nb_output_dims);
			EXPECT_EQ(la->elt->nb_input_dims, lb->elt->nb_input_dims);
		}
		EXPECT_EQ(la, nullptr);
		EXPECT_EQ(lb, nullptr);
		// Bodies and every other statement extension.
		EXPECT_TRUE(osl_generic_equal(sa->extension, sb->extension));
	}
}

/** OpenScop -> isl -> OpenScop leaves `scop` the same, and isl -> OpenScop -> isl is stable. */
void expect_round_trip(isl_ctx *ctx, const osl_scop *scop) {
	Scop copy(osl_scop_clone(scop));
	IslScop isl = pesto::ir::to_isl(ctx, scop);
	pesto::ir::to_osl(isl, copy.get());
	expect_same_scop(ctx, scop, copy.get());

	// Twice: the second trip starts from relations isl wrote.
	Scop twice(osl_scop_clone(copy.get()));
	IslScop isl2 = pesto::ir::to_isl(ctx, copy.get());
	pesto::ir::to_osl(isl2, twice.get());
	expect_same_scop(ctx, copy.get(), twice.get());

	// apply_schedule with the scop's own schedule changes nothing either.
	Scop rescheduled(osl_scop_clone(scop));
	isl_union_map *schedule = isl.schedule();
	pesto::ir::apply_schedule(rescheduled.get(), schedule);
	isl_union_map_free(schedule);
	expect_same_scop(ctx, scop, rescheduled.get());
}

TEST_F(OslIsl, HandBuiltScopsRoundTrip) {
	osl_relation_p r =
		relation(OSL_TYPE_READ, 2, 1, 0, 1, {{0, -1, 0, 0, 0, 1}, {1, 0, 1, -1, 0, 0}, {1, 0, -1, 1, 0, 1}});
	osl_relation_p w = relation(OSL_TYPE_WRITE, 2, 1, 0, 1, {{0, -1, 0, 0, 0, 2}, {0, 0, -1, 1, 0, 0}});
	osl_relation_p s = relation(OSL_TYPE_MAY_WRITE, 1, 1, 0, 1, {{0, -1, 0, 0, 3}});
	Scop scop(one_loop_scop({r, w, s}, {{2, "B"}, {1, "A"}, {3, "x"}}));
	expect_round_trip(ctx(), scop.get());

	osl_relation_p domain =
		unite(relation(OSL_TYPE_DOMAIN, 1, 0, 0, 0, {{1, 1, 0}, {1, -1, 3}}),
			  relation(OSL_TYPE_DOMAIN, 1, 0, 1, 0, {{1, 1, 0, -10}, {1, -1, 0, 12}, {0, 1, -3, -1}}));
	Statement st{
		.domain = domain,
		.scattering = relation(OSL_TYPE_SCATTERING, 2, 1, 1, 0,
							   {{1, -4, 0, 1, 0, 0}, {1, 4, 0, -1, 0, 3}, {0, 0, -1, 1, 0, 0}, {0, 1, 0, 0, -2, 0}}),
		.accesses = {},
		.iterators = {"i"},
	};
	Scop unions(make_scop({}, universe_context(0), {st}, {}));
	expect_round_trip(ctx(), unions.get());
}

std::vector<fs::path> files_in(const fs::path &dir, std::string_view extension) {
	std::vector<fs::path> files;
	for (const fs::directory_entry &e : fs::directory_iterator(dir)) {
		if (e.path().extension() == extension)
			files.push_back(e.path());
	}
	std::ranges::sort(files);
	return files;
}

Scop read_c(const fs::path &file, const fs::path &dir) {
	pesto::Bundle bundle = pesto::read_source(file, dir / file.filename());
	return Scop(bundle.ir<pesto::ir::OpenScopIR>().release());
}

Scop read_osl(const fs::path &file) {
	FILE *f = fopen(file.c_str(), "r");
	if (f == nullptr)
		throw std::runtime_error("cannot open " + file.string());
	osl_scop_p scop = osl_scop_read(f);
	fclose(f);
	return Scop(scop);
}

/** The C sources of the regression fixtures and of test/GTest/data. */
std::vector<fs::path> c_sources() {
	std::vector<fs::path> files = files_in(PESTO_FIXTURE_DIR, ".c");
	for (const fs::path &p : files_in(PESTO_TEST_DATA_DIR, ".c"))
		files.push_back(p);
	return files;
}

TEST_F(OslIsl, EveryFixtureRoundTrips) {
	pesto::util::TemporaryDirectory dir;
	const std::vector<fs::path> files = c_sources();
	ASSERT_GE(files.size(), 10u);
	for (const fs::path &file : files) {
		SCOPED_TRACE(file.filename().string());
		Scop scop = read_c(file, dir.path());
		ASSERT_NE(scop, nullptr);
		expect_round_trip(ctx(), scop.get());
	}
}

TEST_F(OslIsl, EveryOpenScopFileRoundTrips) {
	for (const fs::path &file : files_in(PESTO_TEST_DATA_DIR, ".scop")) {
		SCOPED_TRACE(file.filename().string());
		Scop scop = read_osl(file);
		ASSERT_NE(scop, nullptr);
		expect_round_trip(ctx(), scop.get());
	}
}

TEST_F(OslIsl, EveryFixtureRoundTripsAfterPluto) {
	pesto::util::TemporaryDirectory dir;
	const pesto::PlutoWrapper pluto({.should_tile = true, .should_parallelize = true});
	std::vector<std::string> skipped;
	int tiled = 0;
	for (const fs::path &file : c_sources()) {
		SCOPED_TRACE(file.filename().string());
		Scop scop = read_c(file, dir.path());
		ASSERT_NE(scop, nullptr);
		try {
			pluto.run(scop.get());
		} catch (const std::exception &e) {
			// Pluto rejects some fixtures (local dims, strides): nothing to round-trip then.
			skipped.push_back(std::format("{}: {}", file.filename().string(), e.what()));
			continue;
		}
		++tiled;
		expect_round_trip(ctx(), scop.get());
	}
	for (const std::string &s : skipped)
		std::fprintf(stderr, "skipped %s\n", s.c_str());
	EXPECT_GE(tiled, 10) << "too few fixtures went through Pluto";
}

/** The `:`-separated kernel sources of PESTO_BENCH_KERNELS. */
std::vector<fs::path> benchmark_sources() {
	std::vector<fs::path> files;
	const char *kernels = std::getenv("PESTO_BENCH_KERNELS");
	if (kernels == nullptr)
		return files;
	std::stringstream list(kernels);
	for (std::string file; std::getline(list, file, ':');) {
		if (!file.empty())
			files.emplace_back(file);
	}
	return files;
}

// Registered by test/regression/benchmarks.cmake, which sets PESTO_BENCH_KERNELS to the sources of the
// kernels of benchmarks.txt.
TEST_F(OslIsl, EveryBenchmarkRoundTrips) {
	const std::vector<fs::path> files = benchmark_sources();
	if (files.empty())
		GTEST_SKIP() << "PESTO_BENCH_KERNELS names no kernel";
	pesto::util::TemporaryDirectory dir;
	const pesto::PlutoWrapper pluto({.should_tile = true, .should_parallelize = true});
	int tiled = 0;
	for (const fs::path &file : files) {
		SCOPED_TRACE(file.string());
		Scop scop = read_c(file, dir.path());
		ASSERT_NE(scop, nullptr);
		expect_round_trip(ctx(), scop.get());
		try {
			pluto.run(scop.get());
		} catch (const std::exception &e) {
			std::fprintf(stderr, "no Pluto round trip for %s: %s\n", file.c_str(), e.what());
			continue;
		}
		++tiled;
		expect_round_trip(ctx(), scop.get());
	}
	std::fprintf(stderr, "%zu benchmarks round-tripped, %d of them after Pluto\n", files.size(), tiled);
}

} // namespace
