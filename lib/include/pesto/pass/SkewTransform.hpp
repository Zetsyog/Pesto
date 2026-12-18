/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace pesto::pass {

/**
 * One new loop index as an affine expression of the original iterators:
 * `name = sum(coeffs[it] * it) + constant`.
 */
struct SkewTarget {
	/** The new index, e.g. "x". */
	std::string name;
	/** Coefficient of each original iterator, e.g. {"i": -1, "j": 1} for x = j - i. */
	std::map<std::string, int> coeffs;
	/** Additive constant, e.g. -1 for x = i - 1. */
	int constant = 0;
};

/** The transform of a SkewPass: one SkewTarget per new loop index, outermost first. */
class SkewTransform {
  public:
	/**
	 * Parses one line, "x = j - i": integer coefficients, iterator names and integer constants,
	 * joined by + and -. Throws std::runtime_error on malformed input.
	 */
	static SkewTarget parse_line(const std::string &line);

	/** Parses the whole transform, one line per new index. */
	static SkewTransform parse(const std::vector<std::string> &lines);

	/** A transform made of `targets`, without parsing. */
	static SkewTransform from_targets(std::vector<SkewTarget> targets) {
		SkewTransform transform;
		transform.targets_ = std::move(targets);
		return transform;
	}

	const std::vector<SkewTarget> &targets() const {
		return targets_;
	}

	/**
	 * `t` with every iterator that `subs` maps replaced by its expression (the name of the
	 * expression is ignored). Zero coefficients are dropped.
	 */
	static SkewTarget substitute(const SkewTarget &t, const std::map<std::string, SkewTarget> &subs);

	/** The right-hand side of `t`, as "c*a + b - 3", for messages. */
	static std::string expr_to_string(const SkewTarget &t);

	/** The original iterators the transform uses, by first target that uses them (alphabetical within one). */
	std::vector<std::string> original_iterators() const;

  private:
	std::vector<SkewTarget> targets_;
};

} // namespace pesto::pass
