#include "loopstats.h"

#include <cstdio>
#include <cstring>
#include <memory>

#include <clan/clan.h>

#include <pesto/PassManager.hpp>
#include <pesto/log/logging.hpp>
#include <pesto/pass/PlutoPass.hpp>

#include "LoopStatsPass.hpp"

int loopstats_run(const char *code, struct loopstats *stats) {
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

	auto statsPass = std::make_unique<LoopStatsPass>();
	LoopStatsPass *statsView = statsPass.get(); // the PassManager owns the pass

	pesto::PassManager passes;
	passes.addPass(std::make_unique<pesto::pass::PlutoPass>());
	passes.addPass(std::move(statsPass));
	passes.run(pesto::Bundle(std::make_unique<pesto::ir::OpenScopIR>(scop)));

	stats->statements = statsView->statements();
	stats->max_schedule_depth = statsView->maxScheduleDepth();
	return 0;
}
