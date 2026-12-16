#pragma once

#include <pesto/pass/Pass.hpp>
#include <pesto/pass/SkewTransform.hpp>

#include <isl/ctx.h>
#include <osl/osl.h>

#include <map>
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
	SkewPass();
	virtual ~SkewPass();

	// A value for each iterator a statement does not have: name -> affine
	// expression of the statement's iterators, the parameters and constants.
	using Substitution = std::map<std::string, SkewTarget>;

	void set_transform(const std::vector<std::string> &lines);
	// One entry per statement, in scop order. Without it, the pass infers the
	// iterators a statement lacks (see inferSubstitution) and warns.
	void set_substitutions(std::vector<Substitution> subs);

	virtual pesto::Bundle apply(pesto::Bundle &&bundle) override;
	virtual std::set<std::string> input_ir() const override;
	virtual std::string output_ir() const override;

  private:
	SkewTransform transform_;
	bool has_transform_ = false;
	std::vector<Substitution> substitutions_;
	bool has_substitutions_ = false;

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
