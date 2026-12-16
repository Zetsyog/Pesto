// Example: run a pesto pass pipeline on a loop nest.
//
// clan extracts the SCoP (OpenScop) of the C code below, libpesto's PassManager runs Pluto on
// it, and the new schedule of each statement is printed.

#include <cstdio>
#include <cstring>
#include <memory>

#include <clan/clan.h>
#include <osl/osl.h>

#include <pesto/Bundle.hpp>
#include <pesto/PassManager.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/log/logging.hpp>
#include <pesto/pass/PlutoPass.hpp>

static const char kKernel[] = R"(
#pragma scop
for (i = 1; i < N - 1; i++)
  for (j = 1; j < N - 1; j++)
    A[i][j] = (A[i - 1][j] + A[i][j - 1] + A[i][j]) / 3;
#pragma endscop
)";

// The OpenScop representation of C code, extracted by clan (nullptr on failure).
static osl_scop_p extract_scop(const char *code) {
	FILE *in = fmemopen(const_cast<char *>(code), std::strlen(code), "r");
	if (in == nullptr) {
		return nullptr;
	}
	clan_options_p options = clan_options_malloc();
	osl_scop_p scop = clan_scop_extract(in, options);
	clan_options_free(options);
	std::fclose(in);
	return scop;
}

int main() {
	pesto::log::set_level(spdlog::level::warn);

	osl_scop_p scop = extract_scop(kKernel);
	if (scop == nullptr) {
		std::fprintf(stderr, "clan could not extract a SCoP\n");
		return 1;
	}

	// The bundle owns the SCoP from here on.
	pesto::Bundle bundle(std::make_unique<pesto::ir::OpenScopIR>(scop));

	pesto::PassManager passes;
	passes.add_pass(std::make_unique<pesto::pass::PlutoPass>());
	bundle = passes.run(std::move(bundle));

	auto *ir = dynamic_cast<pesto::ir::OpenScopIR *>(bundle.get_ir());
	if (ir == nullptr) {
		std::fprintf(stderr, "the pipeline did not produce OpenScop\n");
		return 1;
	}
	int count = 0;
	for (osl_statement_p s = ir->c_scop()->statement; s != nullptr; s = s->next) {
		std::printf("statement %d, schedule after Pluto:\n", count++);
		osl_relation_print(stdout, s->scattering);
	}
	std::printf("%d statement(s) scheduled\n", count);
	return 0;
}
