#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

#include <pesto/config.hpp>

#include "Options.hpp"
#include "pipeline/PassManagerBuilder.hpp"
#if PESTO_HAS_PASS_PLUTO
#include "pipeline/PlutoPB.hpp"
#endif
#include "pipeline/param_constraint_json.hpp"
#include <pesto/ParamConstraint.hpp>
#include <pesto/PassManager.hpp>
#if PESTO_HAS_PLUTO
#include <pesto/PlutoWrapper.hpp>
#endif
#include <pesto/byproduct/HeaderFile.hpp>
#include <pesto/byproduct/OutputSourceFile.hpp>
#include <pesto/byproduct/SideSourceFile.hpp>
#if PESTO_HAS_CLOOG
#include <pesto/ir/ClastIR.hpp>
#endif
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/log/logging.hpp>
#include <pesto/metadata/FileInfo.hpp>
#if PESTO_HAS_PASS_GEN_CLAST
#include <pesto/pass/GenClastPass.hpp>
#endif
#if PESTO_HAS_PASS_PARAM_TILING
#include <pesto/pass/ParamTilingPass.hpp>
#endif
#if PESTO_HAS_PASS_PLUTO
#include <pesto/pass/PlutoPass.hpp>
#endif
#if PESTO_HAS_PASS_SKEW
#include <pesto/pass/SkewPass.hpp>
#endif
#if PESTO_HAS_PASS_TPZ_TILING
#include <pesto/pass/TpzTilingPass.hpp>
#endif
#include <pesto/pipeline/load.hpp>
#include <pesto/source.hpp>
#include <pesto/util/TemporaryDirectory.hpp>

#if PESTO_HAS_CLOOG
#include <cloog/cloog.h>
#endif
#include <osl/generic.h>
#include <osl/macros.h>
#include <osl/relation.h>
#include <osl/scop.h>
#include <osl/strings.h>
#include <osl/util.h>

#include <spdlog/sinks/ostream_sink.h>

namespace {

std::unique_ptr<pesto::Options> parse(std::vector<std::string> args) {
	std::vector<char *> argv;
	for (auto &arg : args) {
		argv.push_back(arg.data());
	}
	argv.push_back(nullptr);
	return pesto::Options::build(static_cast<int>(args.size()), argv.data());
}

TEST(Logging, SetLevelAppliesToExistingAndFutureLoggers) {
	pesto::log::set_level(spdlog::level::warn);
	EXPECT_EQ(pesto::log::get_logger("test/logging-level")->level(), spdlog::level::warn);
	for (const auto &sink : pesto::log::sinks()) {
		EXPECT_EQ(sink->level(), spdlog::level::warn);
	}
	pesto::log::set_level(spdlog::level::info);
	EXPECT_EQ(pesto::log::get_logger("test/logging-level")->level(), spdlog::level::info);
}

TEST(Logging, LeavesTheEmbeddingProgramsLoggersAlone) {
	// A host logger with the name of a pesto one.
	auto host = std::make_shared<spdlog::logger>("source");
	spdlog::register_logger(host);
	const auto global_level = spdlog::get_level();

	auto ours = pesto::log::get_logger("source");
	pesto::log::set_level(spdlog::level::err);

	EXPECT_NE(ours.get(), host.get());
	EXPECT_EQ(spdlog::get("source").get(), host.get());
	EXPECT_EQ(spdlog::get_level(), global_level);
	EXPECT_NE(host->level(), spdlog::level::err);

	pesto::log::set_level(spdlog::level::info);
	spdlog::drop("source");
}

TEST(Logging, SetSinksRedirectsExistingAndFutureLoggers) {
	const auto previous = pesto::log::sinks();
	std::ostringstream out;
	auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(out);
	sink->set_pattern("%n:%v");
	pesto::log::set_sinks({sink});

	pesto::log::get_logger("test/sinks-existing")->warn("one");
	pesto::log::get_logger("test/sinks-future")->warn("two");
	pesto::log::set_sinks(previous);

	EXPECT_NE(out.str().find("test/sinks-existing:one"), std::string::npos) << out.str();
	EXPECT_NE(out.str().find("test/sinks-future:two"), std::string::npos) << out.str();
}

TEST(Logging, SetPatternFormatsEveryLine) {
	auto logger = pesto::log::get_logger("test/logging-pattern");
	pesto::log::set_pattern("<%n|%v>");
	testing::internal::CaptureStderr();
	logger->warn("hello");
	logger->flush();
	const std::string out = testing::internal::GetCapturedStderr();
	pesto::log::set_pattern("[%T] [%^%l%$] [%n] %v");
	EXPECT_NE(out.find("<test/logging-pattern|hello>"), std::string::npos) << out;
}

TEST(Options, HelpAndVersionDoNotRequireAnInput) {
	EXPECT_TRUE(parse({"pesto", "--help"})->print_usage());
	EXPECT_TRUE(parse({"pesto", "--version"})->print_version());
	EXPECT_FALSE(parse({"pesto"})->is_valid());
}

TEST(Options, RejectsInvalidArguments) {
	EXPECT_THROW(parse({"pesto", "--unknown", "input.c"}), std::invalid_argument);
	EXPECT_THROW(parse({"pesto", "-o"}), std::invalid_argument);
	EXPECT_THROW(parse({"pesto", "first.c", "second.c"}), std::invalid_argument);
}

TEST(Options, RepeatedParsesHaveIndependentFlags) {
	auto first = parse({"pesto", "--debug", "--readscop", "first.scop"});
	EXPECT_TRUE(first->debug());
	EXPECT_TRUE(first->read_scop());
	first.reset();
	auto second = parse({"pesto", "--debug", "second.c"});
	EXPECT_TRUE(second->debug());
	EXPECT_FALSE(second->read_scop());
	EXPECT_EQ(second->output_path(), "second.pesto.c");
	EXPECT_FALSE(parse({"pesto", "third.c"})->debug());
}

class TestIR : public pesto::ir::IR {
  public:
	static constexpr std::string_view kId = "test-ir";
	std::string_view id() const override { return kId; }
};

class RecordingPass : public pesto::pass::IPass {
  public:
	RecordingPass(bool &was_called, std::string accepted, std::optional<std::string> produced = std::nullopt)
		: IPass("recording"), was_called_(was_called), accepted_(std::move(accepted)), produced_(std::move(produced)) {}
	std::set<std::string_view> input_irs() const override { return {accepted_}; }
	std::optional<std::string_view> output_ir() const override {
		if (!produced_) {
			return std::nullopt;
		}
		return *produced_;
	}
	pesto::Bundle apply(pesto::Bundle &&bundle) override {
		was_called_ = true;
		return std::move(bundle);
	}

  private:
	bool &was_called_;
	std::string accepted_;
	std::optional<std::string> produced_;
};

TEST(PassManager, RejectsIncompatibleIRBeforeApplyingPass) {
	bool was_called = false;
	pesto::PassManager pm;
	pm.add_pass(std::make_unique<RecordingPass>(was_called, "different-ir"));
	EXPECT_EQ(pm.size(), 1u);
	try {
		pm.run(pesto::Bundle(std::make_unique<TestIR>()));
		ADD_FAILURE() << "no exception";
	} catch (const std::runtime_error &e) {
		// The message names the pass and the IR: a library caller may not see the logs.
		EXPECT_NE(std::string(e.what()).find("'recording'"), std::string::npos) << e.what();
		EXPECT_NE(std::string(e.what()).find("'test-ir'"), std::string::npos) << e.what();
	}
	EXPECT_FALSE(was_called);
}

TEST(MetadataContainer, FindNeverStores) {
	pesto::MetadataContainer metadata;
	EXPECT_EQ(metadata.find<int>(), nullptr);
	EXPECT_FALSE(metadata.has<int>());
	metadata.set(3);
	ASSERT_NE(metadata.find<int>(), nullptr);
	EXPECT_EQ(*metadata.find<int>(), 3);
	const auto &read_only = metadata;
	EXPECT_EQ(read_only.get<int>(), 3);
	EXPECT_THROW(read_only.get<double>(), std::out_of_range);
	EXPECT_EQ(metadata.get<double>(), 0.0); // the non-const get() stores a default
	EXPECT_EQ(metadata.size(), 2u);
}

TEST(MetadataContainer, FindIsConstOnAConstContainer) {
	pesto::MetadataContainer metadata;
	metadata.set(3);
	const auto &read_only = metadata;
	static_assert(std::is_same_v<decltype(metadata.find<int>()), int *>);
	static_assert(std::is_same_v<decltype(read_only.find<int>()), const int *>);
	EXPECT_EQ(read_only.find<int>(), metadata.find<int>());
}

TEST(PassManager, RunsCompatiblePass) {
	bool was_called = false;
	pesto::PassManager pm;
	pm.add_pass(std::make_unique<RecordingPass>(was_called, "test-ir"));
	auto result = pm.run(pesto::Bundle(std::make_unique<TestIR>()));
	EXPECT_TRUE(was_called);
	EXPECT_EQ(result.ir_id(), "test-ir");
}

TEST(PassManager, RejectsNullPass) {
	pesto::PassManager pm;
	EXPECT_THROW(pm.add_pass(nullptr), std::invalid_argument);
}

TEST(PassManager, RejectsAChainThatCannotRun) {
	bool was_called = false;
	pesto::PassManager pm;
	pm.add_pass(std::make_unique<RecordingPass>(was_called, "test-ir", "other-ir"));
	EXPECT_THROW(pm.add_pass(std::make_unique<RecordingPass>(was_called, "test-ir")), std::invalid_argument);
	EXPECT_NO_THROW(pm.add_pass(std::make_unique<RecordingPass>(was_called, "other-ir")));
}

TEST(PassManager, AcceptsAnyPassAfterAnUnknownOutput) {
	bool was_called = false;
	pesto::PassManager pm;
	pm.add_pass(std::make_unique<RecordingPass>(was_called, "test-ir"));
	EXPECT_NO_THROW(pm.add_pass(std::make_unique<RecordingPass>(was_called, "other-ir")));
}

TEST(Bundle, TypedIRAccessChecksTheId) {
	pesto::Bundle bundle(std::make_unique<TestIR>());
	EXPECT_NE(bundle.ir_as<TestIR>(), nullptr);
	EXPECT_EQ(bundle.ir_as<pesto::ir::OpenScopIR>(), nullptr);
	EXPECT_NO_THROW(bundle.ir<TestIR>());
	EXPECT_THROW(bundle.ir<pesto::ir::OpenScopIR>(), std::runtime_error);

	pesto::Bundle empty;
	EXPECT_EQ(empty.ir_id(), pesto::Bundle::kEmptyId);
	EXPECT_EQ(empty.ir_as<TestIR>(), nullptr);
	EXPECT_THROW(empty.ir<TestIR>(), std::runtime_error);
}

TEST(Bundle, TypedIRAccessIsConstOnAConstBundle) {
	pesto::Bundle bundle(std::make_unique<TestIR>());
	const auto &read_only = bundle;
	static_assert(std::is_same_v<decltype(bundle.ir_as<TestIR>()), TestIR *>);
	static_assert(std::is_same_v<decltype(read_only.ir_as<TestIR>()), const TestIR *>);
	static_assert(std::is_same_v<decltype(bundle.ir<TestIR>()), TestIR &>);
	static_assert(std::is_same_v<decltype(read_only.ir<TestIR>()), const TestIR &>);
	EXPECT_EQ(read_only.ir_as<TestIR>(), bundle.ir_as<TestIR>());
	EXPECT_EQ(&read_only.ir<TestIR>(), bundle.ir_as<TestIR>());
	EXPECT_THROW(read_only.ir<pesto::ir::OpenScopIR>(), std::runtime_error);
}

TEST(OpenScopIR, ReleaseGivesUpOwnership) {
	osl_scop_p scop = osl_scop_malloc();
	osl_scop_p released = nullptr;
	{
		pesto::ir::OpenScopIR ir(scop);
		EXPECT_EQ(ir.scop(), scop);
		released = ir.release();
		EXPECT_EQ(ir.scop(), nullptr);
	}
	EXPECT_EQ(released, scop); // still alive after the IR is gone
	osl_scop_free(released);
}

#if PESTO_HAS_PASS_SKEW
TEST(SkewPass, AcceptsTheOpenScopIRIdentifier) {
	pesto::pass::SkewPass pass;
	EXPECT_EQ(pass.input_irs().count(pesto::ir::OpenScopIR::kId), 1u);
	EXPECT_EQ(pass.output_ir(), pesto::ir::OpenScopIR::kId);
}
#endif

#if PESTO_HAS_PASS_SKEW
TEST(SkewTransform, SubstitutesAnAbsentIterator) {
	using pesto::pass::SkewTransform;
	auto x = SkewTransform::parse_line("x = i + 2*j - 1");
	auto j = SkewTransform::parse_line("j = i - N + 3");
	auto t = SkewTransform::substitute(x, {{"j", j}});
	EXPECT_EQ(t.name, "x");
	EXPECT_EQ(t.coeffs, (std::map<std::string, int>{{"N", -2}, {"i", 3}}));
	EXPECT_EQ(t.constant, 5);
	EXPECT_EQ(SkewTransform::expr_to_string(t), "-2*N + 3*i + 5");

	// A term that cancels out disappears; a target without the name is unchanged.
	auto y =
		SkewTransform::substitute(SkewTransform::parse_line("y = j - i"), {{"j", SkewTransform::parse_line("j = i")}});
	EXPECT_TRUE(y.coeffs.empty());
	EXPECT_EQ(SkewTransform::expr_to_string(y), "0");
	auto z = SkewTransform::substitute(SkewTransform::parse_line("z = k"), {{"j", j}});
	EXPECT_EQ(z.coeffs, (std::map<std::string, int>{{"k", 1}}));
}
#endif

#if PESTO_HAS_PASS_SKEW
TEST(SkewTransform, AcceptsOneLeadingSign) {
	using pesto::pass::SkewTransform;
	auto t = SkewTransform::parse_line("x = -i + N");
	EXPECT_EQ(t.coeffs, (std::map<std::string, int>{{"N", 1}, {"i", -1}}));
	EXPECT_EQ(SkewTransform::parse_line("j = -1").constant, -1);
	EXPECT_THROW(SkewTransform::parse_line("x = - - i"), std::runtime_error);
	EXPECT_THROW(SkewTransform::parse_line("x = i + - j"), std::runtime_error);
	EXPECT_THROW(SkewTransform::parse_line("x = -"), std::runtime_error);
}
#endif

#if PESTO_HAS_PASS_GEN_CLAST
TEST(GenClast, RejectsStatementsWithoutBodies) {
	auto *scop = osl_scop_malloc();
	scop->statement = osl_statement_malloc();
	pesto::Bundle bundle(std::make_unique<pesto::ir::OpenScopIR>(scop));
	pesto::pass::GenClastPass pass;
	EXPECT_THROW(pass.apply(std::move(bundle)), std::runtime_error);
}
#endif

// A scop with parameters N and M and an unconstrained context.
osl_scop_p make_param_scop() {
	osl_scop_p scop = osl_scop_malloc();
	scop->context = osl_relation_pmalloc(osl_util_get_precision(), 0, 4);
	osl_relation_set_attributes(scop->context, 0, 0, 0, 2);
	osl_relation_set_type(scop->context, OSL_TYPE_CONTEXT);
	char *names[] = {(char *)"N", (char *)"M", nullptr};
	osl_strings_p strings = osl_strings_malloc();
	for (char **n = names; *n; ++n) {
		osl_strings_add(strings, *n);
	}
	scop->parameters = osl_generic_shell(strings, osl_strings_interface());
	return scop;
}

// Evaluates every context row at (N, M).
bool context_holds(osl_scop_p scop, long n, long m) {
	osl_relation_p rel = scop->context;
	for (int r = 0; r < rel->nb_rows; r += 1) {
		long v = osl_int_get_si(rel->precision, rel->m[r][1]) * n + osl_int_get_si(rel->precision, rel->m[r][2]) * m +
				 osl_int_get_si(rel->precision, rel->m[r][3]);
		bool is_equality = osl_int_zero(rel->precision, rel->m[r][0]);
		if (is_equality ? v != 0 : v < 0) {
			return false;
		}
	}
	return true;
}

struct ScopGuard {
	osl_scop_p scop = make_param_scop();
	~ScopGuard() { osl_scop_free(scop); }
};

TEST(ParamConstraint, DefaultIsNonNegativeParameters) {
	ScopGuard g;
	pesto::apply_param_constraint(g.scop, pesto::ParamConstraint());
	EXPECT_TRUE(context_holds(g.scop, 0, 0));
	EXPECT_FALSE(context_holds(g.scop, -1, 0));
	EXPECT_FALSE(context_holds(g.scop, 0, -1));
}

TEST(ParamConstraint, NoneLeavesContextUntouched) {
	ScopGuard g;
	pesto::apply_param_constraint(g.scop, pesto::ParamConstraint::none());
	EXPECT_EQ(g.scop->context->nb_rows, 0);
}

TEST(ParamConstraint, PerParameterBoundsDefaultOthersToZero) {
	ScopGuard g;
	pesto::apply_param_constraint(g.scop, pesto::ParamConstraint(pesto::ParamConstraint::PerParam{{"N", 11}}));
	EXPECT_TRUE(context_holds(g.scop, 11, 0));
	EXPECT_FALSE(context_holds(g.scop, 10, 0));
	EXPECT_FALSE(context_holds(g.scop, 11, -1));
}

TEST(ParamConstraint, IslExpression) {
	ScopGuard g;
	pesto::apply_param_constraint(g.scop, pesto::ParamConstraint(std::string("N > 10 and M > 25 and M >= N")));
	EXPECT_TRUE(context_holds(g.scop, 11, 26));
	EXPECT_FALSE(context_holds(g.scop, 10, 26));
	EXPECT_FALSE(context_holds(g.scop, 11, 25));
	EXPECT_FALSE(context_holds(g.scop, 30, 29));
	// every parameter is also >= 0
	ScopGuard h;
	pesto::apply_param_constraint(h.scop, pesto::ParamConstraint(std::string("N > -5")));
	EXPECT_TRUE(context_holds(h.scop, 0, 0));
	EXPECT_FALSE(context_holds(h.scop, -1, 0));
	EXPECT_FALSE(context_holds(h.scop, 0, -1));
}

TEST(ParamConstraint, RejectsUnsupportedConstraints) {
	using PC = pesto::ParamConstraint;
	for (const PC &c : {PC(PC::PerParam{{"K", 1}}), PC(std::string("K > 3")), PC(std::string("N < 0 or N > 5")), PC(-2),
						PC(PC::PerParam{{"N", -1}}), PC(std::string("N = -3")), PC(std::string("N % 2 = 0")),
						PC(std::string("N >")), PC(std::string("N > 3 and N < 2"))}) {
		ScopGuard g;
		EXPECT_THROW(pesto::apply_param_constraint(g.scop, c), std::invalid_argument) << c.str();
	}
}

TEST(ParamConstraint, ParsesJsonForms) {
	auto logger = pesto::log::get_logger("test");
	using pesto::pipeline::Json;
	using pesto::pipeline::parse_param_constraint;
	EXPECT_TRUE(parse_param_constraint(nullptr, "k", *logger).is_none());
	EXPECT_THROW(parse_param_constraint(-1, "k", *logger), std::invalid_argument);
	EXPECT_EQ(std::get<int>(parse_param_constraint(10, "k", *logger).spec), 10);
	EXPECT_EQ(std::get<int>(parse_param_constraint(0, "k", *logger).spec), 0);
	EXPECT_THROW(parse_param_constraint(-2, "k", *logger), std::invalid_argument);
	EXPECT_THROW(parse_param_constraint(Json{{"N", -3}}, "k", *logger), std::invalid_argument);
	auto per = parse_param_constraint(Json{{"N", 11}, {"M", 26}}, "k", *logger);
	EXPECT_EQ((std::get<pesto::ParamConstraint::PerParam>(per.spec)),
			  (pesto::ParamConstraint::PerParam{{"N", 11}, {"M", 26}}));
	EXPECT_EQ(std::get<std::string>(parse_param_constraint("N > 10", "k", *logger).spec), "N > 10");
	EXPECT_THROW(parse_param_constraint(true, "k", *logger), std::invalid_argument);
	EXPECT_THROW(parse_param_constraint(Json{{"N", "x"}}, "k", *logger), std::invalid_argument);
	EXPECT_THROW(parse_param_constraint(Json::array({1}), "k", *logger), std::invalid_argument);
}

#if PESTO_HAS_PASS_GEN_CLAST
TEST(GenClast, DefaultCodegenContextIsZero) {
	pesto::pass::GenClastPass pass;
	EXPECT_EQ(std::get<int>(pass.options().codegen_context.spec), 0);
}
#endif

#if PESTO_HAS_PASS_PLUTO
TEST(PlutoOptions, RejectsInvalidTileSizes) {
	for (const std::vector<int> &sizes : {std::vector<int>{0}, {-1, 3}, {}}) {
		const pesto::PlutoWrapper::Options options{.tile_sizes = sizes};
		EXPECT_THROW(pesto::PlutoWrapper{options}, std::invalid_argument);
		EXPECT_THROW(pesto::pass::PlutoPass({.pluto = options}), std::invalid_argument);
	}
	EXPECT_THROW(pesto::pipeline::load_pipeline_from_string(
					 R"({"passes": [{"uuid": "pluto", "options": {"tile-sizes": [0]}}]})"),
				 std::invalid_argument);
}
#endif

#if PESTO_HAS_PASS_PLUTO
TEST(PlutoOptions, JsonKeysSetTheOptionsFields) {
	using pesto::pass::PlutoPass;
	pesto::pipeline::PassManagerBuilder builder;
	pesto::pipeline::PlutoPB pb;
	const auto json = pesto::pipeline::Json::parse(R"({"uuid": "pluto", "options": {
		"tile": true, "parallel": true, "silent": false, "fuse": "smart", "tile-sizes": [64, 16],
		"iss": true, "ft": 1, "codegen_context": false, "check_legality": false}})");
	const auto pass = pb.build(builder, json);
	const auto &options = dynamic_cast<const PlutoPass &>(*pass).options();

	EXPECT_TRUE(options.pluto.should_tile);
	EXPECT_TRUE(options.pluto.should_parallelize);
	EXPECT_FALSE(options.pluto.is_silent);
	EXPECT_EQ(options.pluto.fuse, pesto::PlutoWrapper::FusePolicy::kSmart);
	EXPECT_EQ(options.pluto.tile_sizes, (std::vector<int>{64, 16}));
	EXPECT_EQ(options.pluto.should_split_index_set, true);
	EXPECT_EQ(options.pluto.first_tiled_depth, 1);
	EXPECT_EQ(options.pluto.parameter_lower_bound, 0);
	EXPECT_FALSE(options.should_check_legality);
	// Keys left out keep pesto's default, or Pluto's for the optional fields.
	EXPECT_TRUE(options.pluto.should_use_isl_dep);
	EXPECT_FALSE(options.pluto.should_use_glpk.has_value());
}
#endif

#if PESTO_HAS_CLOOG
// Post-Pluto scops of test/GTest/data, made by pesto with a dump-osl pass after Pluto.
osl_scop_p read_scop(const std::string &name) {
	const std::string path = std::string(PESTO_TEST_DATA_DIR) + "/" + name;
	FILE *file = fopen(path.c_str(), "r");
	if (!file) {
		throw std::runtime_error("cannot open " + path);
	}
	osl_scop_p scop = osl_scop_read(file);
	fclose(file);
	return scop;
}
#endif

#if PESTO_HAS_CLOOG
// Applies `pass` to a fresh bundle of `scop_name` and prints the resulting clast.
std::string apply_and_print(pesto::pass::IPass &pass, const std::string &scop_name, const std::filesystem::path &dir) {
	std::filesystem::create_directories(dir);
	pesto::Bundle bundle(std::make_unique<pesto::ir::OpenScopIR>(read_scop(scop_name)));
	bundle.metadata.set(pesto::metadata::FileInfo{dir / "input.c", dir / "output.c"});
	pesto::Bundle result = pass.apply(std::move(bundle));

	auto &clast = result.ir<pesto::ir::ClastIR>();
	char *text = nullptr;
	size_t size = 0;
	FILE *stream = open_memstream(&text, &size);
	clast_pprint(stream, clast.root(), 0, clast.cloog_options());
	fclose(stream);
	std::string printed(text, size);
	free(text);
	return printed;
}
#endif

#if PESTO_HAS_PLUTO && PESTO_HAS_CLAN
// The scop of test/GTest/data/tri.c, scheduled by `pluto` and printed.
std::string schedule_tri(const pesto::PlutoWrapper &pluto) {
	pesto::util::TemporaryDirectory dir;
	pesto::Bundle bundle = pesto::read_source(std::string(PESTO_TEST_DATA_DIR) + "/tri.c", dir.path() / "tri.pesto.c");
	osl_scop_p scop = bundle.ir<pesto::ir::OpenScopIR>().release();
	pluto.run(scop);
	char *text = nullptr;
	size_t size = 0;
	FILE *stream = open_memstream(&text, &size);
	osl_scop_print(stream, scop);
	fclose(stream);
	std::string printed(text, size);
	free(text);
	osl_scop_free(scop);
	return printed;
}
#endif

#if PESTO_HAS_PLUTO && PESTO_HAS_CLAN
TEST(PlutoWrapper, RunsOnItsOwnAndKeepsNoState) {
	const pesto::PlutoWrapper pluto({.should_tile = true});

	const std::string first = schedule_tri(pluto);
	EXPECT_FALSE(first.empty());
	EXPECT_EQ(schedule_tri(pluto), first);
}
#endif

#if PESTO_HAS_PLUTO && PESTO_HAS_CLAN
TEST(PlutoWrapper, RepeatsTheLastTileSize) {
	auto schedule = [](std::vector<int> sizes) {
		return schedule_tri(pesto::PlutoWrapper({.should_tile = true, .tile_sizes = std::move(sizes)}));
	};
	const std::string repeated = schedule({7});
	EXPECT_EQ(repeated, schedule({7, 7}));
	EXPECT_NE(repeated, schedule({7, 32}));
}
#endif

#if PESTO_HAS_PASS_PARAM_TILING
pesto::pass::ParamTilingPass::Options algebraic_tiling() {
	using pesto::pass::ParamTilingPass;
	return {
		.should_gen_trahrhe = true,
		.tiling_types = {ParamTilingPass::TilingType::kAlgebraic},
		.bound_correction_strategy = ParamTilingPass::BoundCorrectionStrategy::kShoutAndDie,
	};
}
#endif

#if PESTO_HAS_CLOOG
// A pass object gives the same result on its second bundle as a fresh object.
template <class Pass> void expect_reusable(const typename Pass::Options &options, const std::string &scop_name) {
	pesto::util::TemporaryDirectory dir;
	Pass reused(options);
	const std::string first = apply_and_print(reused, scop_name, dir.path() / "first");
	const std::string second = apply_and_print(reused, scop_name, dir.path() / "second");
	Pass fresh(options);
	const std::string from_fresh = apply_and_print(fresh, scop_name, dir.path() / "fresh");

	EXPECT_FALSE(first.empty());
	EXPECT_EQ(first, second);
	EXPECT_EQ(first, from_fresh);
}
#endif

#if PESTO_HAS_PASS_PARAM_TILING
TEST(PassReuse, ParamTilingKeepsNoStateBetweenRuns) {
	expect_reusable<pesto::pass::ParamTilingPass>(algebraic_tiling(), "tri.scop");
}
#endif

#if PESTO_HAS_PASS_TPZ_TILING
TEST(PassReuse, TpzTilingKeepsNoStateBetweenRuns) {
	expect_reusable<pesto::pass::TpzTilingPass>(pesto::pass::TpzTilingPass::Options(), "jac.scop");
}
#endif

#if PESTO_HAS_CLOOG
// A pass that writes headers needs the output path: it never falls back to the current directory.
template <class Pass> void expect_headers_need_file_info(const typename Pass::Options &options, const char *scop_name) {
	pesto::util::TemporaryDirectory dir;
	const auto cwd = std::filesystem::current_path();
	std::filesystem::current_path(dir.path());
	Pass pass(options);
	pesto::Bundle bundle(std::make_unique<pesto::ir::OpenScopIR>(read_scop(scop_name)));
	EXPECT_THROW(pass.apply(std::move(bundle)), std::invalid_argument);
	const bool wrote_something =
		std::filesystem::directory_iterator(dir.path()) != std::filesystem::directory_iterator();
	std::filesystem::current_path(cwd);
	EXPECT_FALSE(wrote_something);
}
#endif

#if PESTO_HAS_PASS_PARAM_TILING
TEST(SideFiles, ParamTilingHeadersNeedFileInfo) {
	expect_headers_need_file_info<pesto::pass::ParamTilingPass>(algebraic_tiling(), "tri.scop");
}
#endif

#if PESTO_HAS_PASS_TPZ_TILING
TEST(SideFiles, TpzTilingHeadersNeedFileInfo) {
	expect_headers_need_file_info<pesto::pass::TpzTilingPass>(pesto::pass::TpzTilingPass::Options(), "jac.scop");
}
#endif

TEST(ByProducts, LookupByTypeFindsSubclasses) {
	struct GuardedHeader : pesto::byproduct::HeaderFile {
		using HeaderFile::HeaderFile;
	};
	pesto::Bundle bundle;
	bundle.add_byproduct(std::make_unique<pesto::byproduct::HeaderFile>("a.h"));
	bundle.add_byproduct(std::make_unique<pesto::byproduct::SideSourceFile>("b.h"));
	bundle.add_byproduct(std::make_unique<GuardedHeader>("c.h"));

	const auto headers = bundle.byproducts_of<pesto::byproduct::HeaderFile>();
	ASSERT_EQ(headers.size(), 2u);
	EXPECT_EQ(headers[0]->path(), "a.h");
	EXPECT_EQ(headers[1]->path(), "c.h");
	EXPECT_EQ(bundle.byproducts_of<pesto::byproduct::SideSourceFile>().size(), 1u);
	EXPECT_TRUE(bundle.byproducts_of<pesto::byproduct::OutputSourceFile>().empty());
}

#if PESTO_HAS_PASS_TPZ_TILING
TEST(ByProducts, TpzTilingRecordsTheHeadersItWrites) {
	pesto::util::TemporaryDirectory dir;
	pesto::Bundle bundle(std::make_unique<pesto::ir::OpenScopIR>(read_scop("jac.scop")));
	bundle.metadata.set(pesto::metadata::FileInfo{dir.path() / "jac.c", dir.path() / "jac.pesto.c"});
	const pesto::Bundle result =
		pesto::pass::TpzTilingPass({.maxcut_source = pesto::pass::TpzTilingPass::MaxcutSource::kTrahrhe})
			.apply(std::move(bundle));

	EXPECT_TRUE(result.byproducts_of<pesto::byproduct::HeaderFile>().empty());
	const auto side_files = result.byproducts_of<pesto::byproduct::SideSourceFile>();
	ASSERT_EQ(side_files.size(), 2u);
	for (const auto *file : side_files) {
		EXPECT_TRUE(std::filesystem::exists(file->path())) << file->path();
	}
	EXPECT_EQ(side_files[0]->path().filename(), "jac.pesto.maxcut.h");
	EXPECT_EQ(side_files[1]->path().filename(), "jac.pesto.trahrhe.n0.h");
}
#endif

#if PESTO_HAS_PASS_TPZ_TILING
TEST(TpzTiling, RejectsCloogSeparation) {
	using pesto::pass::TpzTilingPass;
	TpzTilingPass::Options options;
	EXPECT_NO_THROW(TpzTilingPass{options});
	options.gen_clast.stmt_opt_first_levels = {-1, -1};
	EXPECT_NO_THROW(TpzTilingPass{options});

	options.gen_clast.stmt_opt_first_levels = {-1, 0};
	EXPECT_THROW(TpzTilingPass{options}, std::invalid_argument);
	options.gen_clast.stmt_opt_first_levels.clear();
	options.gen_clast.opt_first_level = 2;
	EXPECT_THROW(TpzTilingPass{options}, std::invalid_argument);
}
#endif

#if PESTO_HAS_PASS_PARAM_TILING
TEST(PassReuse, ScheduledFallbackLeavesTheOptionsUnchanged) {
	using pesto::pass::ParamTilingPass;
	auto options = algebraic_tiling();
	options.skewed_tiles_policy = ParamTilingPass::SkewedTilesPolicy::kScheduled;
	ParamTilingPass pass(options);

	pesto::util::TemporaryDirectory dir;
	const std::string first = apply_and_print(pass, "jac.scop", dir.path() / "first");
	EXPECT_EQ(pass.options().tiling_types, options.tiling_types);
	EXPECT_EQ(apply_and_print(pass, "jac.scop", dir.path() / "second"), first);
}
#endif

#if PESTO_HAS_PASS_PLUTO && PESTO_HAS_PASS_TPZ_TILING && PESTO_HAS_PASS_CLOOG_CODEGEN
TEST(Pipeline, RejectsInvalidConfigurations) {
	using pesto::pipeline::load_pipeline;
	using pesto::pipeline::load_pipeline_from_string;
	EXPECT_THROW(load_pipeline_from_string("{"), std::invalid_argument);
	EXPECT_THROW(load_pipeline_from_string(R"({"passes": [{"uuid": "no-such-pass"}]})"), std::invalid_argument);
	EXPECT_THROW(load_pipeline_from_string(R"({"passes": [{"uuid": "pluto", "tile": 3}]})"), std::invalid_argument);
	EXPECT_THROW(load_pipeline_from_string(R"({"passes": [{"uuid": "isl-tpz-tiling"}, {"uuid": "pluto"}]})"),
				 std::invalid_argument);
	EXPECT_THROW(load_pipeline("no-such-file.json"), std::runtime_error);
	EXPECT_NO_THROW(load_pipeline_from_string(R"({"passes": [{"uuid": "pluto"}, {"uuid": "codegen-cloog"}]})"));
}
#endif

#if PESTO_HAS_CLAN && PESTO_HAS_PASS_PLUTO && PESTO_HAS_PASS_PARAM_TILING && PESTO_HAS_PASS_CLOOG_CODEGEN
// The library calls of doc/library.md give the file the command line writes.
TEST(Pipeline, LibraryRunMatchesTheCommandLine) {
	const std::string config = R"({"passes": [
		{"uuid": "pluto", "options": {"tile": true, "parallel": true}},
		{"uuid": "param-tiling", "types": ["algebraic"]},
		{"uuid": "codegen-cloog"}
	]})";
	pesto::util::TemporaryDirectory dir;
	const auto input = std::filesystem::path(PESTO_TEST_DATA_DIR) / "tri.c";

	const auto from_library = dir.path() / "library.c";
	pesto::PassManager passes = pesto::pipeline::load_pipeline_from_string(config);
	pesto::Bundle bundle = passes.run(pesto::read_source(input, from_library));
	pesto::emit_source(bundle);

	const auto config_file = dir.path() / "config.json";
	std::ofstream(config_file) << config;
	const auto from_cli = dir.path() / "cli.c";
	const std::string command =
		std::string(PESTO_CLI) + " -q -c " + config_file.string() + " -o " + from_cli.string() + " " + input.string();
	ASSERT_EQ(std::system(command.c_str()), 0);

	auto read = [](const std::filesystem::path &path) {
		std::ifstream file(path);
		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	};
	const std::string library_text = read(from_library);
	EXPECT_NE(library_text.find("#pragma omp parallel for"), std::string::npos);
	// The two runs differ only in the name of the output, which the tile headers are named after.
	std::string cli_text = read(from_cli);
	for (std::string::size_type at = 0; (at = cli_text.find("cli.", at)) != std::string::npos;) {
		cli_text.replace(at, 4, "library.");
	}
	EXPECT_EQ(library_text, cli_text);
}
#endif

std::vector<std::string> split(const std::string &list) {
	std::vector<std::string> items;
	std::stringstream stream(list);
	for (std::string item; std::getline(stream, item, ',');) {
		if (!item.empty()) {
			items.push_back(item);
		}
	}
	return items;
}

// The passes lib/CMakeLists.txt built are registered; a pipeline naming one it left out names the
// switches that build it.
TEST(Pipeline, RegistersTheBuiltPassesAndNamesTheMissingSwitches) {
	auto builder = pesto::pipeline::PassManagerBuilder::create_default();
	for (const std::string &uuid : split(PESTO_TEST_BUILT_PASSES)) {
		EXPECT_TRUE(builder->has_pass_builder(uuid)) << uuid;
	}
	for (const std::string &entry : split(PESTO_TEST_MISSING_PASSES)) {
		const std::string uuid = entry.substr(0, entry.find('|'));
		const std::string switches = entry.substr(entry.find('|') + 1);
		EXPECT_FALSE(builder->has_pass_builder(uuid)) << uuid;
		try {
			pesto::pipeline::load_pipeline_from_string(R"({"passes": [{"uuid": ")" + uuid + R"("}]})");
			ADD_FAILURE() << "a pipeline with the missing pass " << uuid << " was accepted";
		} catch (const std::invalid_argument &e) {
			EXPECT_NE(std::string(e.what()).find("was not built"), std::string::npos) << e.what();
			EXPECT_NE(std::string(e.what()).find(switches), std::string::npos) << e.what();
		}
	}
}

} // namespace
