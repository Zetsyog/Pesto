/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <cstring>
#include <format>
#include <iostream>
#include <regex>
#include <set>
#include <string>

#include <cloog/isl/backend.h>
#include <isl/ctx.h>
#include <isl/options.h>

#include <pesto/ParamConstraint.hpp>
#include <pesto/ir/ClastIR.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/metadata/Macro.hpp>
#include <pesto/metadata/VarDecl.hpp>
#include <pesto/pass/CloogCodegenPass.hpp>
#include <pesto/pass/GenClastPass.hpp>
#include <pesto/support/clast.h>
#include <pesto/support/osl.h>

using namespace pesto::pass;
using namespace pesto;

namespace {

/**
 * Rename scattering dimensions whose name clashes with an identifier of the SCoP.
 *
 * Clan names scalar scattering dimensions b0, b1, ... and every scattering name
 * is declared as a long int local of the generated block. A program variable of
 * the same name (deriche has DATA_TYPE b1, b2) is then shadowed: `b1 = 0.5`
 * silently becomes `b1 = 0`. A statement's own iterators are not clashes: the
 * statement macro takes them as arguments.
 */
void rename_clashing_scatnames(osl_scop_p scop, std::shared_ptr<spdlog::logger> &logger) {
	osl_scatnames_p scatnames = (osl_scatnames_p)osl_generic_lookup(scop->extension, OSL_URI_SCATNAMES);
	if (scatnames == nullptr || scatnames->names == nullptr) {
		return;
	}

	std::set<std::string> used;
	auto add_identifiers = [&](const std::string &text, const std::set<std::string> &except) {
		static const std::regex kIdent("[A-Za-z_][A-Za-z0-9_]*");
		for (auto it = std::sregex_iterator(text.begin(), text.end(), kIdent); it != std::sregex_iterator(); ++it) {
			if (except.count(it->str()) == 0) {
				used.insert(it->str());
			}
		}
	};

	if (scop->parameters != nullptr) {
		osl_strings_p params = (osl_strings_p)scop->parameters->data;
		for (size_t i = 0; params != nullptr && i < osl_strings_size(params); i++) {
			used.insert(params->string[i]);
		}
	}
	// Not the arrays extension: Clan lists loop iterators there too. The bodies
	// hold every identifier the generated code can actually refer to.
	for (osl_statement_p st = scop->statement; st != nullptr; st = st->next) {
		osl_body_p body = (osl_body_p)osl_generic_lookup(st->extension, OSL_URI_BODY);
		if (body == nullptr) {
			continue;
		}
		std::set<std::string> iterators;
		for (size_t i = 0; body->iterators != nullptr && i < osl_strings_size(body->iterators); i++) {
			iterators.insert(body->iterators->string[i]);
		}
		char *expr = osl_strings_sprint(body->expression);
		add_identifiers(expr, iterators);
		free(expr);
	}

	std::set<std::string> taken(used);
	for (size_t i = 0; i < osl_strings_size(scatnames->names); i++) {
		taken.insert(scatnames->names->string[i]);
	}

	osl_loop_p loops = (osl_loop_p)osl_generic_lookup(scop->extension, OSL_URI_LOOP);
	for (size_t i = 0; i < osl_strings_size(scatnames->names); i++) {
		std::string name = scatnames->names->string[i];
		if (!used.contains(name)) {
			continue;
		}
		std::string fresh = "__pesto_" + name;
		while (taken.contains(fresh)) {
			fresh += "_";
		}
		taken.insert(fresh);
		logger->debug("scattering dimension '{}' clashes with a program identifier, renamed '{}'", name, fresh);

		for (osl_loop_p l = loops; l != nullptr; l = l->next) {
			if (l->iter != nullptr && name == l->iter) {
				free(l->iter);
				l->iter = strdup(fresh.c_str());
			}
		}
		free(scatnames->names->string[i]);
		scatnames->names->string[i] = strdup(fresh.c_str());
	}
}

} // namespace

GenClastPass::Options GenClastPass::Options::for_tiling() {
	Options options;
	options.opt_first_level = -1;
	options.opt_last_level = 1;
	return options;
}

GenClastPass::GenClastPass() : GenClastPass(Options()) {}

GenClastPass::GenClastPass(Options options) : IPass("clast-gen"), options_(std::move(options)) {}

GenClastPass::~GenClastPass() {}

Bundle GenClastPass::apply(Bundle &&bundle) {
	ir::OpenScopIR *scop_ir = bundle.ir_as<pesto::ir::OpenScopIR>();
	auto &var_decl = bundle.metadata.get<pesto::metadata::VarDecl>();
	auto &macro = bundle.metadata.get<pesto::metadata::Macro>();

	osl_scop_p scop = scop_ir->scop();

	rename_clashing_scatnames(scop, this->logger_);

	// Declare scatterting iterators as variables
	osl_scatnames_p scatnames = (osl_scatnames_p)osl_generic_lookup(scop->extension, OSL_URI_SCATNAMES);
	if (scatnames != nullptr) {
		for (size_t i = 0; i < osl_strings_size(scatnames->names); i++) {
			var_decl.add_var(scatnames->names->string[i]);
		}
	}

	// Add macro for statements
	osl_statement_p statement = scop->statement;

	int idx = 0;
	while (statement != NULL) {
		osl_body_p body = (osl_body_p)osl_generic_lookup(statement->extension, OSL_URI_BODY);
		if (body == NULL) {
			throw std::runtime_error("Clast generation requires a body for every statement");
		}
		int it_size = osl_strings_size(body->iterators);
		// osl statements are 1-indexed
		std::string args = std::string("");
		for (int i = 0; i < it_size; i += 1) {
			if (i != 0) {
				args += ", ";
			}
			args += body->iterators->string[i];
		}
		char *str = osl_strings_sprint(body->expression);
		std::string stmt_body = std::string(str);
		macro.define_func(std::format("S{}", idx + 1), args, stmt_body);
		logger_->debug("Defined macro S{}({}) as '{}'", idx + 1, args.c_str(), stmt_body.c_str());

		free(str);

		idx += 1;
		statement = statement->next;
	}

	CloogState *cloog_state = cloog_state_malloc();
	{
		// isl has no public setter for its convex hull algorithm: go through its
		// option parser, as the isl command-line tools do.
		const char *argv[] = {"pesto", options_.should_use_convex_hull_fm ? "--convex-hull=fm" : "--convex-hull=wrap"};
		if (isl_ctx_parse_options(cloog_state->backend->ctx, 2, (char **)argv, ISL_ARG_ALL) < 0) {
			logger_->warn("could not set the isl convex hull algorithm, keeping isl's default");
		}
	}
	CloogOptions *cloog_options = cloog_options_malloc(cloog_state);
	// CLooG prints its INFO lines itself: silence them along with pesto's own.
	cloog_options->quiet = this->logger_->should_log(spdlog::level::info) ? 0 : 1;

	unsigned int statement_count = osl_statement_number(scop->statement);

	// Sanity checks for statement-wise optimization levels
	if (options_.stmt_opt_first_levels.size() > 0) {
		if (options_.stmt_opt_last_levels.size() != statement_count) {
			logger_->error(
				"stmtLastOptLevel size must be equal to the number of statements in the scop. Found {}, expected {}.",
				options_.stmt_opt_last_levels.size(), statement_count);
			throw std::invalid_argument("stmtLastOptLevel size must be equal to the number of statements in the scop.");
		}
		if (options_.stmt_opt_first_levels.size() != statement_count) {
			logger_->error(
				"stmtFirstOptLevel size must be equal to the number of statements in the scop. Found {}, expected {}.",
				options_.stmt_opt_first_levels.size(), statement_count);
			throw std::invalid_argument("stmtFirstOptLevel size must be equal to the number of statements in the scop");
		}
		if (options_.stmt_opt_first_levels.size() != options_.stmt_opt_last_levels.size()) {
			logger_->error("stmtFirstOptLevel and stmtLastOptLevel must have the same size. First: {}, Last: {}.",
						   options_.stmt_opt_first_levels.size(), options_.stmt_opt_last_levels.size());
			throw std::invalid_argument("stmtFirstOptLevel and stmtLastOptLevel must have the same size");
		}
		if (options_.stmt_opt_first_levels.size() != statement_count) {
			logger_->error("stmtFirstOptLevel and stmtLastOptLevel size must be equal to the number of statements in "
						   "the scop. Found {}, expected {}.",
						   options_.stmt_opt_first_levels.size(), statement_count);
			throw std::invalid_argument(
				"stmtFirstOptLevel and stmtLastOptLevel size must be equal to the number of statements in the scop");
		}

		logger_->info("Using statement-wise optimization levels");
	}

	// Use statement-wise optimization levels if provided, otherwise use the global ones
	if (options_.stmt_opt_first_levels.size() > 0) {
		cloog_options->fs_ls_size = options_.stmt_opt_first_levels.size();

		cloog_options->ls = (int *)malloc(cloog_options->fs_ls_size * sizeof(int));
		cloog_options->fs = (int *)malloc(cloog_options->fs_ls_size * sizeof(int));

		for (int i = 0; i < cloog_options->fs_ls_size; i++) {
			cloog_options->fs[i] = options_.stmt_opt_first_levels[i];
			cloog_options->ls[i] = options_.stmt_opt_last_levels[i];
		}
	} else {
		cloog_options->l = options_.opt_last_level;
		cloog_options->f = options_.opt_first_level;
	}

	cloog_options->stop = options_.stop_level;
	cloog_options->sh = options_.should_compute_simple_hulls ? 1 : 0;
	cloog_options->first_unroll = options_.first_unroll_dimension;
	cloog_options->backtrack = options_.should_backtrack ? 1 : 0;
	cloog_options->nosimplify = options_.should_simplify ? 0 : 1;
	cloog_options->esp = options_.should_spread_equalities ? 1 : 0;
	cloog_options->strides = 1;

	// data.cloogOptions->override = 1;

	cloog_options->save_domains = 1;
	cloog_options->openscop = 1;
	cloog_options->language = CLOOG_LANGUAGE_C;

	apply_param_constraint(scop, options_.codegen_context);

	CloogInput *input = cloog_input_from_osl_scop(cloog_state, scop);
	// input is freed by cloog_clast_create_from_input
	CloogProgram *program = nullptr;

	program = cloog_program_alloc(input->context, input->ud, cloog_options);
	free(input);

	program = cloog_program_generate(program, cloog_options);

	struct clast_stmt *root = cloog_clast_create(program, cloog_options);
	pesto_clast_annotate_loops(scop, root);

	auto clast_ir = std::make_unique<ir::ClastIR>(cloog_state, cloog_options, program, root, statement_count);
	bundle.set_ir(std::move(clast_ir));
	return std::move(bundle);
}
