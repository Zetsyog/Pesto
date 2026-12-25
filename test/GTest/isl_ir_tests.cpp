// The isl IR (pesto/ir/IslIR.hpp): the schedule tree built from OpenScop scatterings, its marks,
// the schedule contract checker, the to-isl and to-openscop passes, and round trips of every
// fixture through them, before and after Pluto.

#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <isl/aff.h>
#include <isl/id.h>
#include <isl/map.h>
#include <isl/schedule.h>
#include <isl/schedule_node.h>
#include <isl/set.h>
#include <isl/union_map.h>
#include <isl/union_set.h>

#include <osl/extensions/loop.h>
#include <osl/extensions/scatnames.h>
#include <osl/generic.h>
#include <osl/scop.h>
#include <osl/statement.h>
#include <osl/strings.h>

#include <pesto/config.hpp>

#include "ir/dependences.hpp"
#include "ir/schedule_tree.hpp"
#include "osl_isl_support.hpp"
#include <pesto/PassManager.hpp>
#if PESTO_HAS_PLUTO
#include <pesto/PlutoWrapper.hpp>
#endif
#include <pesto/ir/IslIR.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/ir/OslIsl.hpp>
#if PESTO_HAS_PASS_TO_ISL
#include <pesto/pass/ToIslPass.hpp>
#endif
#if PESTO_HAS_PASS_TO_OPENSCOP
#include <pesto/pass/ToOpenScopPass.hpp>
#endif
#include <pesto/source.hpp>
#include <pesto/util/TemporaryDirectory.hpp>

namespace {

using namespace osl_isl_test;
using pesto::ir::IslIR;

/* ---- Helpers --------------------------------------------------------------------------------- */

/** A scop read from the C source `code`, a scop pragma region around plain loops. */
Scop scop_of(const std::string &code) {
	pesto::util::TemporaryDirectory dir;
	const fs::path file = dir.path() / "kernel.c";
	std::ofstream(file) << code;
	return read_c(file, dir.path() / "out");
}

/** The pairs of instances `schedule` orders strictly, `a` before `b`, on `domains`. */
isl_union_map *order_of(__isl_take isl_union_map *schedule, __isl_take isl_union_set *domains) {
	schedule = isl_union_map_intersect_domain(schedule, domains);
	isl_union_map *padded = pesto::ir::detail::pad_schedule(schedule);
	isl_union_map *before = isl_union_map_lex_lt_union_map(isl_union_map_copy(padded), padded);
	return before;
}

/**
 * Two scops order their statement instances the same way, on their (equal) domains, once the tile
 * dims are folded.
 */
::testing::AssertionResult same_order(isl_ctx *ctx, const osl_scop *a, const osl_scop *b) {
	IslScop ia = pesto::ir::to_isl(ctx, a);
	IslScop ib = pesto::ir::to_isl(ctx, b);
	pesto::ir::detail::fold_tile_dims(ia, a);
	pesto::ir::detail::fold_tile_dims(ib, b);
	isl_union_set *da = ia.domains();
	isl_union_set *db = ib.domains();
	const isl_bool same_domains = isl_union_set_is_equal(da, db);
	isl_union_map *oa = order_of(ia.schedule(), da);
	isl_union_map *ob = order_of(ib.schedule(), db);
	const isl_bool same = isl_union_map_is_equal(oa, ob);
	std::string text = to_string(oa) + "\n  vs\n" + to_string(ob);
	isl_union_map_free(oa);
	isl_union_map_free(ob);
	if (same_domains != isl_bool_true)
		return ::testing::AssertionFailure() << "the domains differ";
	if (same != isl_bool_true)
		return ::testing::AssertionFailure() << "the orders differ:\n" << text;
	return ::testing::AssertionSuccess();
}

/** The contract holds for `ir`: no violation. */
::testing::AssertionResult contract_holds(const IslIR &ir) {
	const std::vector<std::string> violations = pesto::ir::check_schedule_contract(ir);
	if (violations.empty())
		return ::testing::AssertionSuccess();
	::testing::AssertionResult result = ::testing::AssertionFailure();
	for (const std::string &v : violations)
		result << "\n  " << v;
	return result;
}

/** The nodes of `schedule`, depth first, as one letter each: D domain, C context, S sequence,
 * F filter, B band (with p if permutable, then one c or - per member), M mark (and its name),
 * L leaf, X other. */
std::string shape_of(isl_schedule_node *node) {
	std::string text;
	switch (isl_schedule_node_get_type(node)) {
	case isl_schedule_node_domain:
		text = "D";
		break;
	case isl_schedule_node_context:
		text = "C";
		break;
	case isl_schedule_node_sequence:
		text = "S";
		break;
	case isl_schedule_node_set:
		text = "T";
		break;
	case isl_schedule_node_filter:
		text = "F";
		break;
	case isl_schedule_node_leaf:
		return "L";
	case isl_schedule_node_band: {
		text = "B";
		if (isl_schedule_node_band_get_permutable(node) == isl_bool_true)
			text += "p";
		const isl_size n = isl_schedule_node_band_n_member(node);
		for (int i = 0; i < n; ++i)
			text += isl_schedule_node_band_member_get_coincident(node, i) == isl_bool_true ? "c" : "-";
		break;
	}
	case isl_schedule_node_mark: {
		isl_id *id = isl_schedule_node_mark_get_id(node);
		text = std::format("M({})", isl_id_get_name(id));
		isl_id_free(id);
		break;
	}
	default:
		text = "X";
	}
	const isl_size n = isl_schedule_node_n_children(node);
	if (n == 1) {
		isl_schedule_node *child = isl_schedule_node_get_child(node, 0);
		text += " " + shape_of(child);
		isl_schedule_node_free(child);
		return text;
	}
	text += "[";
	for (int i = 0; i < n; ++i) {
		isl_schedule_node *child = isl_schedule_node_get_child(node, i);
		text += (i ? " | " : "") + shape_of(child);
		isl_schedule_node_free(child);
	}
	return text + "]";
}

std::string shape_of(const IslIR &ir) {
	isl_schedule_node *root = isl_schedule_get_root(ir.schedule());
	std::string text = shape_of(root);
	isl_schedule_node_free(root);
	return text;
}

/**
 * to-isl, then to-openscop, on a copy of `scop`: through the passes, or through IslIR alone in a
 * pesto built without them.
 */
Scop through_isl(const osl_scop *scop) {
#if PESTO_HAS_PASS_TO_ISL && PESTO_HAS_PASS_TO_OPENSCOP
	pesto::Bundle bundle(std::make_unique<pesto::ir::OpenScopIR>(osl_scop_clone(scop)));
	pesto::PassManager pm;
	pm.add_pass(std::make_unique<pesto::pass::ToIslPass>());
	pm.add_pass(std::make_unique<pesto::pass::ToOpenScopPass>());
	bundle = pm.run(std::move(bundle));
	return Scop(bundle.ir<pesto::ir::OpenScopIR>().release());
#else
	IslIR ir(osl_scop_clone(scop));
	return Scop(ir.release_openscop());
#endif
}

/** The IR of `scop` keeps the contract, and the trip to OpenScop and back keeps its order. */
void expect_isl_round_trip(isl_ctx *ctx, const osl_scop *scop) {
	{
		IslIR ir(osl_scop_clone(scop));
		EXPECT_TRUE(contract_holds(ir)) << shape_of(ir);
	}
	Scop back = through_isl(scop);
	ASSERT_NE(back, nullptr);
	EXPECT_TRUE(same_order(ctx, scop, back.get()));
	// The second trip starts from what the first one wrote, and changes nothing.
	Scop twice = through_isl(back.get());
	expect_same_scop(ctx, back.get(), twice.get());
}

class IslIRTest : public ::testing::Test {
  protected:
	isl_ctx *ctx() { return ctx_.get(); }

  private:
	Ctx ctx_{isl_ctx_alloc()};
};

const char *const kTwoNests = R"(
void kernel(int n, double a[100][100], double b[100][100]) {
	int i, j;
#pragma scop
	for (i = 0; i < n; ++i)
		for (j = 0; j < n; ++j) {
			a[i][j] = i + j;
			b[i][j] = 2 * a[i][j];
		}
	for (i = 0; i < n; ++i)
		for (j = 0; j < n; ++j)
			a[i][j] += b[j][i];
#pragma endscop
}
)";

const char *const kStencil = R"(
void kernel(int t_max, int n, double a[100]) {
	int t, i;
#pragma scop
	for (t = 0; t < t_max; ++t)
		for (i = 1; i < n - 1; ++i)
			a[i] = (a[i - 1] + a[i] + a[i + 1]) / 3;
#pragma endscop
}
)";

const char *const kReduction = R"(
void kernel(int n, double a[100][100], double x[100], double y[100]) {
	int i, j;
#pragma scop
	for (i = 0; i < n; ++i)
		for (j = 0; j < n; ++j)
			y[i] = y[i] + a[i][j] * x[j];
#pragma endscop
}
)";

/* ---- Tree building --------------------------------------------------------------------------- */

TEST_F(IslIRTest, TwoDPlusOneGivesSequencesAndParallelBands) {
	PESTO_TEST_REQUIRES(PESTO_HAS_CLAN);
	Scop scop = scop_of(kTwoNests);
	ASSERT_NE(scop, nullptr);
	IslIR ir(osl_scop_clone(scop.get()));
	// One sequence for the two nests, one band per nest, one sequence for the two statements of
	// the first; every loop is parallel (no dependence crosses an iteration of i or j).
	EXPECT_EQ(shape_of(ir), "D C S[F Bpcc S[F L | F L] | F Bpcc L]");
	EXPECT_TRUE(contract_holds(ir));
}

TEST_F(IslIRTest, StencilBandIsSplitWhereADistanceIsNegative) {
	PESTO_TEST_REQUIRES(PESTO_HAS_CLAN);
	Scop scop = scop_of(kStencil);
	ASSERT_NE(scop, nullptr);
	IslIR ir(osl_scop_clone(scop.get()));
	// a[i] at (t, i) reads a[i+1], written at (t-1, i+1): distance (1, -1). t carries it; i is
	// not permutable with t, so the band splits, and i is not parallel either (it carries the
	// (0, 1) flow on a[i-1]).
	EXPECT_EQ(shape_of(ir), "D C Bp- Bp- L");
	EXPECT_TRUE(contract_holds(ir));
}

TEST_F(IslIRTest, ReductionLoopIsNotCoincident) {
	PESTO_TEST_REQUIRES(PESTO_HAS_CLAN);
	Scop scop = scop_of(kReduction);
	ASSERT_NE(scop, nullptr);
	IslIR ir(osl_scop_clone(scop.get()));
	EXPECT_EQ(shape_of(ir), "D C Bpc- L");
	EXPECT_TRUE(contract_holds(ir));
}

TEST_F(IslIRTest, DependencesAreTheMemoryOnes) {
	PESTO_TEST_REQUIRES(PESTO_HAS_CLAN);
	Scop scop = scop_of(kReduction);
	ASSERT_NE(scop, nullptr);
	IslIR ir(osl_scop_clone(scop.get()));
	isl_union_map *deps = ir.dependences();
	// y[i] is read and written at every (i, j): flow, anti and output along j.
	isl_union_map *expected =
		isl_union_map_read_from_str(ctx(), "[n] -> { S_0[i, j] -> S_0[i, j'] : 0 <= i < n and 0 <= j < j' < n }");
	// Dependences live in the IR's context; compare them as strings in ours.
	isl_union_map *actual = isl_union_map_read_from_str(ctx(), to_string(deps).c_str());
	isl_union_map_free(deps);
	EXPECT_EQ(isl_union_map_is_equal(actual, expected), isl_bool_true) << to_string(actual);
	isl_union_map_free(actual);
	isl_union_map_free(expected);
}

#if PESTO_HAS_PLUTO && PESTO_HAS_CLAN
TEST_F(IslIRTest, PlutoTilesBecomeTileAndPointBands) {
	Scop scop = scop_of(kTwoNests);
	ASSERT_NE(scop, nullptr);
	const std::vector<int> iterators = {scop->statement->domain->nb_output_dims,
										scop->statement->next->domain->nb_output_dims,
										scop->statement->next->next->domain->nb_output_dims};
	const pesto::PlutoWrapper pluto({.should_tile = true, .should_parallelize = true});
	pluto.run(scop.get());
	ASSERT_GT(scop->statement->domain->nb_output_dims, iterators[0]) << "Pluto added no tile dim";

	IslIR ir(osl_scop_clone(scop.get()));
	// The tile dims are folded back: the domains are the statements' own iterators again.
	for (std::size_t k = 0; k < iterators.size(); ++k) {
		isl_set *domain = ir.scop().domain(k);
		EXPECT_EQ(isl_set_dim(domain, isl_dim_set), iterators[k]) << "statement " << k;
		isl_set_free(domain);
	}
	const std::string shape = shape_of(ir);
	EXPECT_NE(shape.find("M(tile) Bp"), std::string::npos) << shape;
	EXPECT_NE(shape.find("M(point) Bp"), std::string::npos) << shape;
	EXPECT_TRUE(contract_holds(ir)) << shape;

	// The schedule is Pluto's, on the original iterators.
	Scop back = through_isl(scop.get());
	EXPECT_TRUE(same_order(ctx(), scop.get(), back.get()));
}
#endif

TEST_F(IslIRTest, UnitEqualitiesAreNotTileDims) {
	// jac.scop: fk0 = 2t - i and fk1 = 2t + i are skewed iterators, named by no body but with no
	// integer division: they stay domain dims.
	Scop scop = read_osl(fs::path(PESTO_TEST_DATA_DIR) / "jac.scop");
	ASSERT_NE(scop, nullptr);
	IslIR ir(osl_scop_clone(scop.get()));
	isl_set *domain = ir.scop().domain(0);
	EXPECT_EQ(isl_set_dim(domain, isl_dim_set), scop->statement->domain->nb_output_dims);
	isl_set_free(domain);
	EXPECT_TRUE(contract_holds(ir)) << shape_of(ir);
}

/* ---- Parallel loops -------------------------------------------------------------------------- */

TEST_F(IslIRTest, ParallelLoopsAreTheOutermostCoincidentMembers) {
	PESTO_TEST_REQUIRES(PESTO_HAS_CLAN);
	Scop scop = scop_of(kTwoNests);
	ASSERT_NE(scop, nullptr);
	IslIR ir(osl_scop_clone(scop.get()));
	const std::vector<pesto::ir::detail::ParallelLoop> loops = pesto::ir::detail::parallel_loops(ir.schedule());
	// isl_schedule_get_map: [nest, i, j, statement]; i is parallel in both nests.
	ASSERT_EQ(loops.size(), 2u);
	EXPECT_EQ(loops[0].dim, 1u);
	EXPECT_EQ(loops[0].statements, (std::vector<std::size_t>{0, 1}));
	EXPECT_EQ(loops[1].dim, 1u);
	EXPECT_EQ(loops[1].statements, (std::vector<std::size_t>{2}));

	isl_union_map *map = isl_schedule_get_map(ir.schedule());
	isl_union_map *expected = isl_union_map_read_from_str(
		ir.ctx(), "[n] -> { S_0[i, j] -> [0, i, j, 0]; S_1[i, j] -> [0, i, j, 1]; S_2[i, j] -> [1, i, j, 0] }");
	map = isl_union_map_intersect_domain(map, ir.scop().domains());
	expected = isl_union_map_intersect_domain(expected, ir.scop().domains());
	EXPECT_EQ(isl_union_map_is_equal(map, expected), isl_bool_true) << to_string(map);
	isl_union_map_free(map);
	isl_union_map_free(expected);
}

TEST_F(IslIRTest, ReleaseWritesTheLoopExtension) {
	PESTO_TEST_REQUIRES(PESTO_HAS_CLAN);
	Scop scop = scop_of(kReduction);
	ASSERT_NE(scop, nullptr);
	IslIR ir(osl_scop_clone(scop.get()));
	Scop back(ir.release_openscop());
	EXPECT_EQ(ir.source(), nullptr);
	EXPECT_THROW(ir.release_openscop(), pesto::ir::ConversionError);

	auto *loop = static_cast<osl_loop_p>(osl_generic_lookup(back->extension, OSL_URI_LOOP));
	ASSERT_NE(loop, nullptr);
	EXPECT_EQ(loop->next, nullptr);
	// The loop on i, and j private, by their scattering names.
	auto *names = static_cast<osl_scatnames_p>(osl_generic_lookup(back->extension, OSL_URI_SCATNAMES));
	ASSERT_NE(names, nullptr);
	ASSERT_EQ(osl_strings_size(names->names), 2u);
	EXPECT_STREQ(loop->iter, names->names->string[0]);
	ASSERT_EQ(loop->nb_stmts, 1);
	EXPECT_EQ(loop->stmt_ids[0], 1);
	EXPECT_STREQ(loop->private_vars, names->names->string[1]);
}

/* ---- The contract checker -------------------------------------------------------------------- */

TEST_F(IslIRTest, CheckerReportsAnIllegalSchedule) {
	PESTO_TEST_REQUIRES(PESTO_HAS_CLAN);
	Scop scop = scop_of(kStencil);
	ASSERT_NE(scop, nullptr);
	IslIR ir(osl_scop_clone(scop.get()));
	// t reversed: every flow along t goes backwards.
	isl_schedule *reversed = isl_schedule_read_from_str(
		ir.ctx(), "{ domain: \"[t_max, n] -> { S_0[t, i] : 0 <= t < t_max and 1 <= i < n - 1 }\", child: "
				  "{ schedule: \"[t_max, n] -> [{ S_0[t, i] -> [(-t)] }, { S_0[t, i] -> [(i)] }]\", "
				  "permutable: 1 } }");
	ASSERT_NE(reversed, nullptr);
	ir.set_schedule(reversed);
	const std::vector<std::string> violations = pesto::ir::check_schedule_contract(ir);
	EXPECT_FALSE(violations.empty());
}

TEST_F(IslIRTest, CheckerReportsAWrongCoincidentFlag) {
	PESTO_TEST_REQUIRES(PESTO_HAS_CLAN);
	Scop scop = scop_of(kReduction);
	ASSERT_NE(scop, nullptr);
	IslIR ir(osl_scop_clone(scop.get()));
	isl_schedule *wrong = isl_schedule_read_from_str(
		ir.ctx(), "{ domain: \"[n] -> { S_0[i, j] : 0 <= i < n and 0 <= j < n }\", child: { context: \"[n] -> "
				  "{ : }\", child: { schedule: \"[n] -> [{ S_0[i, j] -> [(i)] }, { S_0[i, j] -> [(j)] }]\", "
				  "permutable: 1, coincident: [ 1, 1 ] } } }");
	ASSERT_NE(wrong, nullptr);
	ir.set_schedule(wrong);
	EXPECT_FALSE(contract_holds(ir));
}

TEST_F(IslIRTest, CheckerReportsAScalarBandMember) {
	PESTO_TEST_REQUIRES(PESTO_HAS_CLAN);
	Scop scop = scop_of(kReduction);
	ASSERT_NE(scop, nullptr);
	IslIR ir(osl_scop_clone(scop.get()));
	isl_schedule *scalar = isl_schedule_read_from_str(
		ir.ctx(), "{ domain: \"[n] -> { S_0[i, j] : 0 <= i < n and 0 <= j < n }\", child: { context: \"[n] -> "
				  "{ : }\", child: { schedule: \"[n] -> [{ S_0[i, j] -> [(0)] }, { S_0[i, j] -> [(i)] }, "
				  "{ S_0[i, j] -> [(j)] }]\", permutable: 1, coincident: [ 1, 1, 0 ] } } }");
	ASSERT_NE(scalar, nullptr);
	ir.set_schedule(scalar);
	EXPECT_FALSE(contract_holds(ir));
}

TEST_F(IslIRTest, SetScheduleRejectsOtherDomains) {
	PESTO_TEST_REQUIRES(PESTO_HAS_CLAN);
	Scop scop = scop_of(kReduction);
	ASSERT_NE(scop, nullptr);
	IslIR ir(osl_scop_clone(scop.get()));
	isl_schedule *other =
		isl_schedule_from_domain(isl_union_set_read_from_str(ir.ctx(), "[n] -> { S_0[i, j] : 0 <= i, j < 2 }"));
	EXPECT_THROW(ir.set_schedule(other), pesto::ir::ConversionError);
	EXPECT_TRUE(contract_holds(ir));
}

/* ---- Passes ---------------------------------------------------------------------------------- */

#if PESTO_HAS_PASS_TO_ISL && PESTO_HAS_PASS_TO_OPENSCOP
TEST(IslIRPasses, AddPassNamesTheMissingConversion) {
	{
		pesto::PassManager pm;
		pm.add_pass(std::make_unique<pesto::pass::ToIslPass>());
		try {
			pm.add_pass(std::make_unique<pesto::pass::ToIslPass>());
			FAIL() << "two to-isl passes in a row were accepted";
		} catch (const std::invalid_argument &e) {
			EXPECT_NE(std::string(e.what()).find("to-openscop"), std::string::npos) << e.what();
		}
	}
	{
		pesto::PassManager pm;
		pm.add_pass(std::make_unique<pesto::pass::ToOpenScopPass>());
		try {
			pm.add_pass(std::make_unique<pesto::pass::ToOpenScopPass>());
			FAIL() << "two to-openscop passes in a row were accepted";
		} catch (const std::invalid_argument &e) {
			EXPECT_NE(std::string(e.what()).find("to-isl"), std::string::npos) << e.what();
		}
	}
}
#endif

TEST(IslIRPasses, NullScopThrows) { EXPECT_THROW(IslIR(nullptr), pesto::ir::ConversionError); }

/* ---- Round trips ----------------------------------------------------------------------------- */

TEST_F(IslIRTest, EveryFixtureRoundTrips) {
	PESTO_TEST_REQUIRES(PESTO_HAS_CLAN);
	pesto::util::TemporaryDirectory dir;
	const std::vector<fs::path> files = c_sources();
	ASSERT_GE(files.size(), 10u);
	for (const fs::path &file : files) {
		SCOPED_TRACE(file.filename().string());
		Scop scop = read_c(file, dir.path());
		ASSERT_NE(scop, nullptr);
		expect_isl_round_trip(ctx(), scop.get());
	}
}

#if PESTO_HAS_PLUTO && PESTO_HAS_CLAN
TEST_F(IslIRTest, EveryFixtureRoundTripsAfterPluto) {
	pesto::util::TemporaryDirectory dir;
	const pesto::PlutoWrapper pluto({.should_tile = true, .should_parallelize = true});
	int tiled = 0;
	for (const fs::path &file : c_sources()) {
		SCOPED_TRACE(file.filename().string());
		Scop scop = read_c(file, dir.path());
		ASSERT_NE(scop, nullptr);
		try {
			pluto.run(scop.get());
		} catch (const std::exception &) {
			continue; // Pluto rejects some fixtures (local dims, strides).
		}
		++tiled;
		expect_isl_round_trip(ctx(), scop.get());
	}
	EXPECT_GE(tiled, 10) << "too few fixtures went through Pluto";
}
#endif

TEST_F(IslIRTest, EveryOpenScopFileRoundTrips) {
	for (const fs::path &file : files_in(PESTO_TEST_DATA_DIR, ".scop")) {
		SCOPED_TRACE(file.filename().string());
		Scop scop = read_osl(file);
		ASSERT_NE(scop, nullptr);
		expect_isl_round_trip(ctx(), scop.get());
	}
}

#if PESTO_HAS_PLUTO && PESTO_HAS_CLAN
// Registered by test/regression/benchmarks.cmake, with PESTO_BENCH_KERNELS.
TEST_F(IslIRTest, EveryBenchmarkRoundTrips) {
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
		expect_isl_round_trip(ctx(), scop.get());
		try {
			pluto.run(scop.get());
		} catch (const std::exception &e) {
			std::fprintf(stderr, "no Pluto round trip for %s: %s\n", file.c_str(), e.what());
			continue;
		}
		++tiled;
		expect_isl_round_trip(ctx(), scop.get());
	}
	std::fprintf(stderr, "%zu benchmarks through the isl IR, %d of them after Pluto\n", files.size(), tiled);
}
#endif

} // namespace
