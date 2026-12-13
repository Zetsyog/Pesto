// Example: a pesto pass. It reads the OpenScop IR and leaves it unchanged.

#pragma once

#include <set>
#include <string>

#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/Pass.hpp>

// Counts the statements of the SCoP and the depth of their schedules.
class LoopStatsPass : public pesto::pass::IPass {
  public:
	LoopStatsPass() : IPass("loop-stats") {}

	pesto::Bundle apply(pesto::Bundle &&bundle) override;

	// The IRs this pass accepts and produces (the PassManager checks the chain).
	std::set<std::string> inputIR() const override {
		return {pesto::ir::OpenScopIR::getID()};
	}
	std::string outputIR() const override {
		return pesto::ir::OpenScopIR::getID();
	}

	int statements() const {
		return statements_;
	}
	int maxScheduleDepth() const {
		return maxScheduleDepth_;
	}

  private:
	int statements_ = 0;
	int maxScheduleDepth_ = 0;
};
