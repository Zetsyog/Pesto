/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <pesto/pass/Pass.hpp>
#include <pesto/pass/SkewTransform.hpp>

#include <isl/ctx.h>
#include <osl/osl.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace pesto::pass {

/**
 * Skews the scattering of a scop with a user-given transform (`skew`), so that the dependence
 * distance vectors land in the trapezoidal cone (1,0)-(1,1). Expects an identity scattering on
 * input (Pluto with identity:true). apply() throws std::runtime_error, with the reason, when the
 * transform does not put the dependences in the cone. See doc/passes/SkewPass.md.
 */
class SkewPass : public pesto::pass::IPass {
  public:
	/**
	 * A value for each iterator a statement does not have: name -> affine expression of the
	 * statement's iterators, the parameters and constants.
	 */
	using Substitution = std::map<std::string, SkewTarget>;

	/** One field per JSON key of doc/passes/SkewPass.md. */
	struct Options {
		/** "transform": one line per new loop index, e.g. "x = j - i". */
		std::vector<std::string> transform;
		/**
		 * "substitute": one entry per statement, in scop order. Unset: the pass infers the
		 * iterators a statement lacks, and warns.
		 */
		std::optional<std::vector<Substitution>> substitutions;
	};

	SkewPass();
	/** Throws std::runtime_error when a transform line cannot be parsed. */
	explicit SkewPass(Options options);
	~SkewPass() override;

	const Options &options() const {
		return options_;
	}

	pesto::Bundle apply(pesto::Bundle &&bundle) override;
	std::set<std::string_view> input_irs() const override;
	std::optional<std::string_view> output_ir() const override;

  private:
	Options options_;
	/* options_.transform, parsed by the constructor. */
	SkewTransform transform_;
	bool has_transform_ = false;
};

} // namespace pesto::pass
