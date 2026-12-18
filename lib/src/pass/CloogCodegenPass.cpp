/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <algorithm>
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

CloogCodegenPass::CloogCodegenPass() : CloogCodegenPass(Options()) {}

CloogCodegenPass::CloogCodegenPass(Options options) : IPass("codegen-cloog"), options_(std::move(options)) {}

CloogCodegenPass::~CloogCodegenPass() {}

std::set<std::string_view> CloogCodegenPass::input_irs() const {
	return {pesto::ir::OpenScopIR::kId, pesto::ir::ClastIR::kId};
}

std::optional<std::string_view> CloogCodegenPass::output_ir() const {
	return std::nullopt;
}

Bundle CloogCodegenPass::apply(Bundle &&bundle) {
	// Keep the workspace alive with the bundle, including for library callers.
	auto &workspace = bundle.metadata.get<std::shared_ptr<util::TemporaryDirectory>>();
	if (!workspace) {
		workspace = std::make_shared<util::TemporaryDirectory>();
	}
	const auto output_path = workspace->path() / "output.cloog.c";
	std::string path = output_path.string();

	if (bundle.ir_id() == pesto::ir::OpenScopIR::kId) {
		logger_->info("Applying GenClastPass to generate Cloog AST from OpenScopIR");
		bundle = GenClastPass(options_.gen_clast).apply(std::move(bundle));
	}

	if (bundle.ir_id() != pesto::ir::ClastIR::kId) {
		logger_->error("CloogCodegenPass: expected ClastIR after GenClastPass, got {}", bundle.ir_id());
		throw std::runtime_error("CloogCodegenPass: expected ClastIR after GenClastPass");
	}

	auto &clast_ir = bundle.ir<pesto::ir::ClastIR>();
	CloogProgram *program = clast_ir.cloog_program();
	CloogOptions *options = clast_ir.cloog_options();
	struct clast_stmt *root = clast_ir.root();
	if (!program || !program->names || !options || !root) {
		throw std::runtime_error("CloogCodegenPass: incomplete Cloog AST");
	}
	// clast_pprint emits these helpers in bounds, but does not define them.
	// Define them at the top of the output, so it builds without benchmark
	// headers and the bounds stay readable. These are CLooG's classic forms,
	// exact for the positive divisors CLooG emits. The %-based floor/ceil
	// division hides the loop trip count from GCC, which then does not
	// vectorize some tpz point loops. The guards keep a definition that comes
	// first, e.g. from the Trahrhe headers, which use the same forms.
	static const char *const kHelpers[][2] = {
		{"ceild", "#define ceild(n, d) (((n) < 0) ? -((-(n)) / (d)) : ((n) + (d) - 1) / (d))"},
		{"floord", "#define floord(n, d) (((n) < 0) ? -((-(n) + (d) - 1) / (d)) : (n) / (d))"},
		{"max", "#define max(x, y) ((x) > (y) ? (x) : (y))"},
		{"min", "#define min(x, y) ((x) < (y) ? (x) : (y))"},
	};
	auto &macro = bundle.metadata.get<pesto::metadata::Macro>();
	for (const auto &[name, definition] : kHelpers) {
		const std::string guard = std::string("#ifndef ") + name;
		if (std::find(macro.verbatim.begin(), macro.verbatim.end(), guard) != macro.verbatim.end()) {
			continue;
		}
		macro.verbatim.push_back(guard);
		macro.verbatim.push_back(definition);
		macro.verbatim.push_back("#endif");
	}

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
