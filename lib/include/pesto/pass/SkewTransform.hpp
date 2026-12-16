#pragma once

#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace pesto::pass {

// A single target row: newName = sum_k coeff[k] * origIterator[k]
// Convention: NEW index expressed in terms of the ORIGINAL iterators.
struct SkewTarget {
	std::string name;				   // e.g. "x"
	std::map<std::string, int> coeffs; // e.g. {"i": -1, "j": 1}  for  x = j - i
	int constant = 0;				   // additive constant, e.g. -1 for  x = L - 1
};

class SkewTransform {
  public:
	// Parse one line "x = j - i" into a SkewTarget.
	// Accepts: integer coeffs, +/- , iterator names. No additive constant,
	// no non-linear terms. Throws std::runtime_error on malformed input.
	static SkewTarget parse_line(const std::string &line);

	// Parse the whole transform (a list of lines).
	static SkewTransform parse(const std::vector<std::string> &lines);

	// Build a transform directly from targets, bypassing the string parser
	// (which rejects additive constants). Used by skew's automatic detection.
	static SkewTransform from_targets(std::vector<SkewTarget> t) {
		SkewTransform st;
		st.targets_ = std::move(t);
		return st;
	}

	const std::vector<SkewTarget> &targets() const {
		return targets_;
	}

	// Replace every name of `t` that `subs` maps by its expression (whose own
	// name is ignored). Zero coefficients are dropped.
	static SkewTarget substitute(const SkewTarget &t, const std::map<std::string, SkewTarget> &subs);

	// "c*a + b - 3": the right-hand side of `t`, for messages.
	static std::string expr_to_string(const SkewTarget &t);

	// The ordered list of original iterators referenced anywhere.
	std::vector<std::string> original_iterators() const;

  private:
	std::vector<SkewTarget> targets_;
};

} // namespace pesto::pass
