/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <fstream>
#include <iostream>

#include <pesto/byproduct/OutputSourceFile.hpp>
#include <pesto/ir/ClastIR.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/metadata/Macro.hpp>
#include <pesto/metadata/VarDecl.hpp>
#include <pesto/pass/CloogCodegenPass.hpp>
#include <pesto/pass/GenClastPass.hpp>
#include <pesto/support/clast.h>
#include <pesto/util/TemporaryDirectory.hpp>

using namespace pesto;
using namespace pesto::pass;

CloogCodegenPass::CloogCodegenPass() : IPass("codegen-cloog"), gen_clast_pass_(std::make_unique<GenClastPass>()) {}

CloogCodegenPass::~CloogCodegenPass() {}

std::set<std::string> CloogCodegenPass::input_ir() const {
	return {pesto::ir::OpenScopIR::get_id(), pesto::ir::ClastIR::get_id()};
}

std::string CloogCodegenPass::output_ir() const {
	return "";
}

Bundle CloogCodegenPass::apply(Bundle &&bundle) {
	// Keep the workspace alive with the bundle, including for library callers.
	auto &workspace = bundle.metadata.get<std::shared_ptr<util::TemporaryDirectory>>();
	if (!workspace) {
		workspace = std::make_shared<util::TemporaryDirectory>();
	}
	const auto output_path = workspace->path() / "output.cloog.c";
	std::string path = output_path.string();

	if (bundle.ir_id() == pesto::ir::OpenScopIR::get_id()) {
		logger_->info("Applying GenClastPass to generate Cloog AST from OpenScopIR");
		bundle = this->gen_clast_pass_->apply(std::move(bundle));
	}

	if (bundle.ir_id() != pesto::ir::ClastIR::get_id()) {
		logger_->error("CloogCodegenPass: expected ClastIR after GenClastPass, got {}", bundle.ir_id().c_str());
		throw std::runtime_error("CloogCodegenPass: expected ClastIR after GenClastPass");
	}

	auto &clast_ir = dynamic_cast<ir::ClastIR &>(*bundle.get_ir());
	CloogProgram *program = clast_ir.get_cloog_program();
	CloogOptions *options = clast_ir.get_cloog_options();
	struct clast_stmt *root = clast_ir.get();
	if (!program || !program->names || !options || !root) {
		throw std::runtime_error("CloogCodegenPass: incomplete Cloog AST");
	}
	// clast_pprint emits these helpers in bounds, but does not define them.
	// Expand them in the private preprocessing stage rather than relying on
	// benchmark headers or adding macros to the user's translation unit.
	auto &macro = bundle.metadata.get<pesto::metadata::Macro>();
	macro.define_func("min", "x,y", "((x) < (y) ? (x) : (y))");
	macro.define_func("max", "x,y", "((x) > (y) ? (x) : (y))");
	macro.define_func("floord", "n,d", "((n)/(d) - ((n)%(d) != 0 && ((n)<0) != ((d)<0)))");
	macro.define_func("ceild", "n,d", "((n)/(d) + ((n)%(d) != 0 && ((n)<0) == ((d)<0)))");

	// Generate variable declarations
	auto &var_decl = bundle.metadata.get<pesto::metadata::VarDecl>();

	// update vardecl metadata

	// Add iterators to var decls
	for (int i = 0; i < program->names->nb_scattering; i += 1) {
		var_decl.add_var(program->names->scattering[i]);
	}

	logger_->info("Writing code to {}", path.c_str());

	FILE *file = fopen(path.c_str(), "w");
	if (!file) {
		throw std::runtime_error("Failed to open generated code file: " + path);
	}
	// then print cloog ast
	clast_pprint(file, root, 0, options);

	const bool write_failed = ferror(file) != 0;
	if (fclose(file) != 0 || write_failed) {
		throw std::runtime_error("Failed to write generated code file: " + path);
	}

	bundle.set_ir(nullptr);
	bundle.add_byproduct(std::make_unique<pesto::byproduct::OutputSourceFile>(output_path));
	return std::move(bundle);
}

void pesto::pass::CloogCodegenPass::set_gen_clast_pass(std::unique_ptr<pesto::pass::GenClastPass> pass) {
	if (!pass) {
		throw std::invalid_argument("CloogCodegenPass: cannot use a null GenClastPass");
	}
	this->gen_clast_pass_ = std::move(pass);
}
