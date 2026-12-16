/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "pipeline/DumpOslPB.hpp"
#include <pesto/pass/DumpOslPass.hpp>

using namespace pesto::pipeline;

DumpOslPB::DumpOslPB() {
	logger_ = log::get_logger("pb/dump-osl");
}

DumpOslPB::~DumpOslPB() {}

std::unique_ptr<pesto::pass::IPass> DumpOslPB::build(PassManagerBuilder &builder, const Json &j) {
	(void)builder;
	check_keys(get_id(), j, {});
	return std::make_unique<pesto::pass::DumpOslPass>();
}