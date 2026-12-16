// Example: a pesto pass. It reads the OpenScop IR and leaves it unchanged.

#pragma once

#include <set>
#include <string>

#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/Pass.hpp>

// What LoopStatsPass found, stored in the bundle's metadata.
struct ScheduleStats {
	int statements = 0;
	int max_schedule_depth = 0;
};

// Counts the statements of the SCoP and the depth of their schedules. Like every pass, it
// keeps no state between runs: its result travels with the bundle.
class LoopStatsPass : public pesto::pass::IPass {
  public:
	LoopStatsPass() : IPass("loop-stats") {}

	pesto::Bundle apply(pesto::Bundle &&bundle) override;

	// The IRs this pass accepts and produces (the PassManager checks the chain).
	std::set<std::string_view> input_irs() const override {
		return {pesto::ir::OpenScopIR::kId};
	}
	std::optional<std::string_view> output_ir() const override {
		return pesto::ir::OpenScopIR::kId;
	}
};
