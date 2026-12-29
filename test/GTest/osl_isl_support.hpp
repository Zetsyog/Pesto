// Helpers shared by the OpenScop/isl tests: RAII, isl comparisons, scop comparison, and the
// fixture and benchmark sources.

#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <isl/ctx.h>
#include <isl/map.h>
#include <isl/set.h>
#include <isl/union_map.h>

#include <osl/generic.h>
#include <osl/macros.h>
#include <osl/relation.h>
#include <osl/relation_list.h>
#include <osl/scop.h>
#include <osl/statement.h>

#include <pesto/config.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/ir/OslIsl.hpp>
#include <pesto/source.hpp>

/** Skips the test unless `feature`, a PESTO_HAS_* macro of pesto/config.hpp, is 1. */
#define PESTO_TEST_REQUIRES(feature)                                                                                   \
	if (!(feature))                                                                                                    \
	GTEST_SKIP() << "pesto was built without " #feature

namespace osl_isl_test {

namespace fs = std::filesystem;

/** The precision of the test relations: multiple precision, or 64 bits in a pesto without GMP. */
inline constexpr int kTestPrecision = PESTO_HAS_GMP ? OSL_PRECISION_MP : OSL_PRECISION_DP;
using pesto::ir::IslScop;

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

inline std::string to_string(isl_set *set) {
	char *s = isl_set_to_str(set);
	std::string r = s ? s : "(null)";
	free(s);
	return r;
}
inline std::string to_string(isl_map *map) {
	char *s = isl_map_to_str(map);
	std::string r = s ? s : "(null)";
	free(s);
	return r;
}
inline std::string to_string(isl_union_map *map) {
	char *s = isl_union_map_to_str(map);
	std::string r = s ? s : "(null)";
	free(s);
	return r;
}

/** Takes `actual`. */
inline ::testing::AssertionResult set_is(isl_set *actual, const char *expected) {
	isl_set *e = isl_set_read_from_str(isl_set_get_ctx(actual), expected);
	const bool ok = e != nullptr && isl_set_is_equal(actual, e) == isl_bool_true;
	auto result = ok ? ::testing::AssertionSuccess()
					 : ::testing::AssertionFailure() << "got " << to_string(actual) << ", expected " << expected;
	isl_set_free(e);
	isl_set_free(actual);
	return result;
}

/** Takes `actual`. */
inline ::testing::AssertionResult map_is(isl_map *actual, const char *expected) {
	isl_map *e = isl_map_read_from_str(isl_map_get_ctx(actual), expected);
	const bool ok = e != nullptr && isl_map_is_equal(actual, e) == isl_bool_true;
	auto result = ok ? ::testing::AssertionSuccess()
					 : ::testing::AssertionFailure() << "got " << to_string(actual) << ", expected " << expected;
	isl_map_free(e);
	isl_map_free(actual);
	return result;
}

/** Takes `actual`. */
inline ::testing::AssertionResult union_map_is(isl_union_map *actual, const char *expected) {
	isl_union_map *e = isl_union_map_read_from_str(isl_union_map_get_ctx(actual), expected);
	const bool ok = e != nullptr && isl_union_map_is_equal(actual, e) == isl_bool_true;
	auto result = ok ? ::testing::AssertionSuccess()
					 : ::testing::AssertionFailure() << "got " << to_string(actual) << ", expected " << expected;
	isl_union_map_free(e);
	isl_union_map_free(actual);
	return result;
}

inline bool same_set(isl_set *a, isl_set *b) {
	const bool ok = isl_set_is_equal(a, b) == isl_bool_true;
	isl_set_free(a);
	isl_set_free(b);
	return ok;
}
inline bool same_map(isl_map *a, isl_map *b) {
	const bool ok = isl_map_is_equal(a, b) == isl_bool_true;
	isl_map_free(a);
	isl_map_free(b);
	return ok;
}

/** Every relation of `a` and `b` describes the same set, and their osl shapes are the same. */
inline void expect_same_scop(isl_ctx *ctx, const osl_scop *a, const osl_scop *b) {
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

inline std::vector<fs::path> files_in(const fs::path &dir, std::string_view extension) {
	std::vector<fs::path> files;
	for (const fs::directory_entry &e : fs::directory_iterator(dir)) {
		if (e.path().extension() == extension)
			files.push_back(e.path());
	}
	std::ranges::sort(files);
	return files;
}

// Without clan, the tests that read C files start with PESTO_TEST_REQUIRES(PESTO_HAS_CLAN).
inline Scop read_c(const fs::path &file, const fs::path &dir) {
#if PESTO_HAS_CLAN
	pesto::Bundle bundle = pesto::read_source(file, dir / file.filename());
	return Scop(bundle.ir<pesto::ir::OpenScopIR>().release());
#else
	(void)dir;
	throw std::logic_error("reading " + file.string() + " needs clan");
#endif
}

inline Scop read_osl(const fs::path &file) {
	FILE *f = fopen(file.c_str(), "r");
	if (f == nullptr)
		throw std::runtime_error("cannot open " + file.string());
	osl_scop_p scop = osl_scop_read(f);
	fclose(f);
	return Scop(scop);
}

/** The C sources of the regression fixtures and of test/GTest/data. */
inline std::vector<fs::path> c_sources() {
	std::vector<fs::path> files = files_in(PESTO_FIXTURE_DIR, ".c");
	for (const fs::path &p : files_in(PESTO_TEST_DATA_DIR, ".c"))
		files.push_back(p);
	return files;
}

/** The `:`-separated kernel sources of PESTO_BENCH_KERNELS. */
inline std::vector<fs::path> benchmark_sources() {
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

} // namespace osl_isl_test
