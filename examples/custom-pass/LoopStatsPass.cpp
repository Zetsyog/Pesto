#include "LoopStatsPass.hpp"

#include <algorithm>

pesto::Bundle LoopStatsPass::apply(pesto::Bundle &&bundle) {
	// The PassManager already checked the IR; ir<T>() throws if it is another one.
	auto &ir = bundle.ir<pesto::ir::OpenScopIR>();
	ScheduleStats stats;
	for (osl_statement_p s = ir.scop()->statement; s != nullptr; s = s->next) {
		++stats.statements;
		stats.max_schedule_depth = std::max(stats.max_schedule_depth, s->scattering->nb_output_dims);
	}
	// Every pass has a logger named after it ("pass/loop-stats").
	logger_->info("{} statement(s), schedule depth {}", stats.statements, stats.max_schedule_depth);
	bundle.metadata.set(stats);
	return std::move(bundle);
}
