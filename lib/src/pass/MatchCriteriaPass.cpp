/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <regex>
#include <stdexcept>

#include <muParser.h>

#include <pesto/pass/MatchCriteriaPass.hpp>

#include <pesto/support/osl.h>

using pesto::Bundle;
using pesto::pass::IPass;
using pesto::pass::MatchCriteriaPass;

MatchCriteriaPass::MatchCriteriaPass() : MatchCriteriaPass(Options()) {}

MatchCriteriaPass::MatchCriteriaPass(Options options) : pesto::pass::IPass("if"), options_(std::move(options)) {
	logger_->debug("criteria: {}", options_.criteria.c_str());
}

MatchCriteriaPass::~MatchCriteriaPass() {}

void MatchCriteriaPass::add_then_pass(std::unique_ptr<IPass> pass) {
	this->then_pass_manager_.add_pass(std::move(pass));
}

void MatchCriteriaPass::add_else_pass(std::unique_ptr<IPass> pass) {
	this->else_pass_manager_.add_pass(std::move(pass));
}

Bundle MatchCriteriaPass::apply(Bundle &&bundle) {
	auto *scop_ir = dynamic_cast<pesto::ir::OpenScopIR *>(bundle.get_ir());
	osl_scop_p scop = scop_ir->c_scop();

	double stmt_nb = osl_statement_number(scop->statement);

	int max_it = 0;
	// count max number of iterator
	osl_statement_p stmt = scop->statement;
	for (; stmt != NULL; stmt = stmt->next) {
		max_it = stmt->domain->nb_output_dims > max_it ? stmt->domain->nb_output_dims : max_it;
	}
	double scop_max_it = max_it;

	mu::Parser parser;
	try {
		parser.DefineVar("scop_max_it", &scop_max_it);
		parser.DefineVar("stmt_nb", &stmt_nb);
	} catch (mu::Parser::exception_type &e) {
		logger_->error("Error defining variables: {}", e.GetMsg().c_str());
	}
	try {
		parser.SetExpr(options_.criteria);
	} catch (mu::Parser::exception_type &e) {
		logger_->error("Error parsing criteria: {}", e.GetMsg().c_str());
	}

	bool is_match;

	try {
		is_match = parser.Eval() != 0;
	} catch (mu::Parser::exception_type &e) {
		logger_->error("Error evaluating criteria: {}", e.GetMsg().c_str());
		throw std::runtime_error("Error evaluating criteria");
	}

	if (is_match) {
		logger_->info("Criteria matched. Applying then passes");
		return this->then_pass_manager_.run(std::move(bundle));
	} else {
		logger_->info("Criteria not matched. Applying else passes");
		return this->else_pass_manager_.run(std::move(bundle));
	}
}
