/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/pass/DumpOsl.hpp>
#include <pesto/passbuilder/DumpOsl.hpp>

using namespace pesto::builder;

OslDumpPB::OslDumpPB() {
	logger = log::get_logger("pb/dump-osl");
}

OslDumpPB::~OslDumpPB() {}

std::unique_ptr<pesto::pass::IPass> OslDumpPB::build(PassManagerBuilder &builder, const json &j) {
	(void)builder;
	checkKeys(getID(), j, {});
	return std::make_unique<pesto::pass::DumpOslPass>("dump.osl");
}