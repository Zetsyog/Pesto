#include "loopstats.h"

#include <cstdio>
#include <cstring>
#include <memory>

#include <clan/clan.h>

#include <pesto/PassManager.hpp>
#include <pesto/log/logging.hpp>
#include <pesto/pass/PlutoPass.hpp>

#include "LoopStatsPass.hpp"

int loopstats_run(const char *code, struct LoopStats *stats) {
	pesto::log::set_level(spdlog::level::warn);

	FILE *in = fmemopen(const_cast<char *>(code), std::strlen(code), "r");
	if (in == nullptr) {
		return 1;
	}
	clan_options_p options = clan_options_malloc();
	osl_scop_p scop = clan_scop_extract(in, options);
	clan_options_free(options);
	std::fclose(in);
	if (scop == nullptr) {
		return 1;
	}

	auto stats_pass = std::make_unique<LoopStatsPass>();
	LoopStatsPass *stats_view = stats_pass.get(); // the PassManager owns the pass

	pesto::PassManager passes;
	passes.add_pass(std::make_unique<pesto::pass::PlutoPass>());
	passes.add_pass(std::move(stats_pass));
	passes.run(pesto::Bundle(std::make_unique<pesto::ir::OpenScopIR>(scop)));

	stats->statements = stats_view->statements();
	stats->max_schedule_depth = stats_view->max_schedule_depth();
	return 0;
}
