/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <format>
#include <iostream>

#include <pesto/support/osl.h>

#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/pass/DumpOslPass.hpp>

using namespace pesto::pass;

// DumpOslPass

namespace {

/** The next dump number of a bundle, shared by every dump-osl entry of its pipeline. */
struct DumpOslCount {
	int next = 0;
};

} // namespace

DumpOslPass::DumpOslPass() : DumpOslPass(Options()) {}

DumpOslPass::DumpOslPass(Options options) : IPass("dump-osl"), options_(std::move(options)) {}

DumpOslPass::~DumpOslPass() {}

pesto::Bundle DumpOslPass::apply(Bundle &&bundle) {
	auto *scop_ir = bundle.ir_as<pesto::ir::OpenScopIR>();
	osl_scop_p scop = scop_ir->scop();
	if (!bundle.metadata.has<DumpOslCount>()) {
		bundle.metadata.set(DumpOslCount{});
	}
	int &count = bundle.metadata.get<DumpOslCount>().next;
	std::string path = std::format("{}.{}.scop", options_.path_prefix, count++);
	logger_->info("Dumping scop to {}", path.c_str());
	FILE *fd = fopen(path.c_str(), "w");
	osl_scop_print(fd, scop);
	fclose(fd);

	return std::move(bundle);
}
