/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/pass/ToOpenScopPass.hpp>

#include <memory>

#include <osl/extensions/scatnames.h>
#include <osl/generic.h>
#include <osl/strings.h>

#include <pesto/metadata/VarDecl.hpp>

using pesto::pass::ToOpenScopPass;

ToOpenScopPass::ToOpenScopPass() : IPass("to-openscop") {}

ToOpenScopPass::~ToOpenScopPass() = default;

pesto::Bundle ToOpenScopPass::apply(Bundle &&bundle) {
	osl_scop_p scop = bundle.ir<pesto::ir::IslIR>().release_openscop();
	// The generated code iterates over the scattering dims, and its parallel loops use lbp/ubp
	// (and their vector and plain forms): declare them, as the pluto pass does.
	auto &var_decl = bundle.metadata.get<pesto::metadata::VarDecl>();
	auto *scatnames = static_cast<osl_scatnames_p>(osl_generic_lookup(scop->extension, OSL_URI_SCATNAMES));
	if (scatnames != nullptr) {
		for (std::size_t i = 0; i < osl_strings_size(scatnames->names); ++i)
			var_decl.add_var(scatnames->names->string[i]);
	}
	var_decl.add_var("lbp, ubp");
	var_decl.add_var("lbv, ubv");
	var_decl.add_var("lb, ub");
	bundle.set_ir(std::make_unique<pesto::ir::OpenScopIR>(scop));
	return std::move(bundle);
}
