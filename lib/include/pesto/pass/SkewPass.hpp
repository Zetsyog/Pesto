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

// Applies a user-specified skewing to the scattering of a scop so that the
// dependence distance vectors land in the fixed trapezoidal cone (1,0)-(1,1).
// Expects an identity scattering on input (Pluto with identity:true). An
// integrated checker verifies the cone and aborts with a precise message if
// the transform does not qualify.
class SkewPass : public pesto::pass::IPass {
  public:
	// A value for each iterator a statement does not have: name -> affine
	// expression of the statement's iterators, the parameters and constants.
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
	std::set<std::string> input_ir() const override;
	std::string output_ir() const override;

  private:
	Options options_;
	// options_.transform, parsed by the constructor.
	SkewTransform transform_;
	bool has_transform_ = false;

	osl_relation_p skew_statement_scattering(osl_statement_p stmt, const std::vector<std::string> &param_names,
											 const Substitution &subs);
	// Value of `iter` for statement `stmtIdx`, which lacks it: the first value
	// of the sibling loop on `iter` when the statement runs before that loop,
	// its exit value (last + 1) when it runs after. Throws when the loop cannot
	// be found or its bound is not a single affine expression.
	SkewTarget infer_substitution(isl_ctx *ctx, osl_scop_p scop, int stmt_idx, const std::string &iter);
	void check_cone(isl_ctx *ctx, osl_scop_p scop);
};

} // namespace pesto::pass
