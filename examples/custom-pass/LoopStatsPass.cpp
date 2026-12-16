#include "LoopStatsPass.hpp"

#include <algorithm>

pesto::Bundle LoopStatsPass::apply(pesto::Bundle &&bundle) {
	auto *ir = dynamic_cast<pesto::ir::OpenScopIR *>(bundle.get_ir());
	statements_ = 0;
	max_schedule_depth_ = 0;
	for (osl_statement_p s = ir->c_scop()->statement; s != nullptr; s = s->next) {
		++statements_;
		max_schedule_depth_ = std::max(max_schedule_depth_, s->scattering->nb_output_dims);
	}
	// Every pass has a logger named after it ("pass/loop-stats").
	logger_->info("{} statement(s), schedule depth {}", statements_, max_schedule_depth_);
	return std::move(bundle);
}
