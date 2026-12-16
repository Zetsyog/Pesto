#include <pesto/pass/SkewTransform.hpp>

#include <cctype>
#include <set>
#include <sstream>

namespace pesto::pass {

// Tokenize the RHS of "name = <expr>" into signed iterator terms.
// Grammar (affine, integer): term (('+'|'-') term)*
//   term := int                 -> additive constant
//         | [int '*'?] iterator -> coefficient * iterator
SkewTarget SkewTransform::parse_line(const std::string &line) {
	auto eq = line.find('=');
	if (eq == std::string::npos)
		throw std::runtime_error("skew: missing '=' in \"" + line + "\"");

	std::string lhs = line.substr(0, eq);
	std::string rhs = line.substr(eq + 1);

	auto trim = [](std::string s) {
		size_t a = s.find_first_not_of(" \t");
		size_t b = s.find_last_not_of(" \t");
		return (a == std::string::npos) ? std::string() : s.substr(a, b - a + 1);
	};

	SkewTarget t;
	t.name = trim(lhs);
	if (t.name.empty())
		throw std::runtime_error("skew: empty target name in \"" + line + "\"");

	std::string expr = rhs;
	int sign = +1;
	size_t i = 0;
	auto skipws = [&]() {
		while (i < expr.size() && std::isspace((unsigned char)expr[i]))
			i++;
	};

	bool should_expect_term = true;
	bool has_seen_any = false;
	bool has_leading_sign = false;
	while (i < expr.size()) {
		skipws();
		if (i >= expr.size())
			break;

		char c = expr[i];
		if (c == '+' || c == '-') {
			// A sign is allowed before the first term only ("x = -i + N").
			if (should_expect_term && (has_seen_any || has_leading_sign))
				throw std::runtime_error("skew: unexpected '" + std::string(1, c) + "' in \"" + line + "\"");
			has_leading_sign = !has_seen_any;
			sign = (c == '-') ? -1 : +1;
			i++;
			should_expect_term = true;
			continue;
		}

		int coeff = 1;
		bool has_coeff = false;
		if (std::isdigit((unsigned char)c)) {
			int val = 0;
			while (i < expr.size() && std::isdigit((unsigned char)expr[i])) {
				val = val * 10 + (expr[i] - '0');
				i++;
			}
			coeff = val;
			has_coeff = true;
			skipws();
			if (i < expr.size() && expr[i] == '*') {
				i++;
				skipws();
			}
		}

		skipws();
		if (i < expr.size() && (std::isalpha((unsigned char)expr[i]) || expr[i] == '_')) {
			// coefficient * iterator
			std::string name;
			while (i < expr.size() && (std::isalnum((unsigned char)expr[i]) || expr[i] == '_')) {
				name += expr[i];
				i++;
			}
			t.coeffs[name] += sign * coeff;
		} else {
			// bare integer -> additive constant
			if (!has_coeff)
				throw std::runtime_error("skew: expected iterator or constant in \"" + line + "\"");
			t.constant += sign * coeff;
		}
		sign = +1;
		should_expect_term = false;
		has_seen_any = true;
	}

	if (should_expect_term)
		throw std::runtime_error("skew: trailing operator in \"" + line + "\"");
	if (!has_seen_any)
		throw std::runtime_error("skew: empty expression in \"" + line + "\"");

	for (auto it = t.coeffs.begin(); it != t.coeffs.end();) {
		if (it->second == 0)
			it = t.coeffs.erase(it);
		else
			++it;
	}
	return t;
}

SkewTransform SkewTransform::parse(const std::vector<std::string> &lines) {
	SkewTransform tr;
	for (const auto &l : lines)
		tr.targets_.push_back(parse_line(l));
	return tr;
}

SkewTarget SkewTransform::substitute(const SkewTarget &t, const std::map<std::string, SkewTarget> &subs) {
	SkewTarget out;
	out.name = t.name;
	out.constant = t.constant;
	for (const auto &[name, coeff] : t.coeffs) {
		auto it = subs.find(name);
		if (it == subs.end()) {
			out.coeffs[name] += coeff;
			continue;
		}
		for (const auto &[n2, c2] : it->second.coeffs)
			out.coeffs[n2] += coeff * c2;
		out.constant += coeff * it->second.constant;
	}
	for (auto it = out.coeffs.begin(); it != out.coeffs.end();) {
		if (it->second == 0)
			it = out.coeffs.erase(it);
		else
			++it;
	}
	return out;
}

std::string SkewTransform::expr_to_string(const SkewTarget &t) {
	std::ostringstream os;
	bool is_first = true;
	auto term = [&](int c, const std::string &name) {
		if (c == 0)
			return;
		if (is_first)
			os << (c < 0 ? "-" : "");
		else
			os << (c < 0 ? " - " : " + ");
		int a = c < 0 ? -c : c;
		if (name.empty())
			os << a;
		else if (a == 1)
			os << name;
		else
			os << a << "*" << name;
		is_first = false;
	};
	for (const auto &[name, c] : t.coeffs)
		term(c, name);
	term(t.constant, "");
	if (is_first)
		os << "0";
	return os.str();
}

std::vector<std::string> SkewTransform::original_iterators() const {
	std::set<std::string> seen;
	std::vector<std::string> order;
	for (const auto &t : targets_)
		for (const auto &kv : t.coeffs)
			if (seen.insert(kv.first).second)
				order.push_back(kv.first);
	return order;
}

} // namespace pesto::pass
