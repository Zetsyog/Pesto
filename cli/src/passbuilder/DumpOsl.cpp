/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "passbuilder/DumpOsl.hpp"
#include <pesto/pass/DumpOslPass.hpp>

using namespace pesto::builder;

OslDumpPB::OslDumpPB() {
	logger_ = log::get_logger("pb/dump-osl");
}

OslDumpPB::~OslDumpPB() {}

std::unique_ptr<pesto::pass::IPass> OslDumpPB::build(PassManagerBuilder &builder, const Json &j) {
	(void)builder;
	check_keys(get_id(), j, {});
	return std::make_unique<pesto::pass::DumpOslPass>("dump.osl");
}