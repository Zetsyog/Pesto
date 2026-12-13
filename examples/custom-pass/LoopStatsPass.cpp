#include "LoopStatsPass.hpp"

#include <algorithm>

pesto::Bundle LoopStatsPass::apply(pesto::Bundle &&bundle) {
	auto *ir = dynamic_cast<pesto::ir::OpenScopIR *>(bundle.get_ir());
	statements_ = 0;
	maxScheduleDepth_ = 0;
	for (osl_statement_p s = ir->c_scop()->statement; s != nullptr; s = s->next) {
		++statements_;
		maxScheduleDepth_ = std::max(maxScheduleDepth_, s->scattering->nb_output_dims);
	}
	// Every pass has a logger named after it ("pass/loop-stats").
	logger->info("{} statement(s), schedule depth {}", statements_, maxScheduleDepth_);
	return std::move(bundle);
}
