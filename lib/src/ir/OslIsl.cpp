/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <algorithm>
#include <charconv>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ir/isl_cpp.hpp"

#include <osl/body.h>
#include <osl/extensions/arrays.h>
#include <osl/extensions/extbody.h>
#include <osl/extensions/scatnames.h>
#include <osl/generic.h>
#include <osl/macros.h>
#include <osl/relation.h>
#include <osl/relation_list.h>
#include <osl/scop.h>
#include <osl/statement.h>
#include <osl/strings.h>
#include <osl/util.h>

#include "ir/osl_isl_relation.hpp"
#include <pesto/ir/OslIsl.hpp>

namespace pesto::ir {

namespace {

constexpr std::string_view kStatementPrefix = "S_";

/** Runs `body`, turning the isl::exception of the C++ bindings into a ConversionError. */
template <typename F> auto guarded(std::string_view what, F &&body) {
	try {
		return std::forward<F>(body)();
	} catch (const isl::exception &e) {
		throw ConversionError(std::format("{}: {}", what, e.what()));
	} catch (const ConversionError &e) {
		throw ConversionError(std::format("{}: {}", what, e.what()));
	}
}

bool is_access_type(int type) {
	return type == OSL_TYPE_READ || type == OSL_TYPE_WRITE || type == OSL_TYPE_MAY_WRITE;
}

std::size_t count_statements(const osl_scop *scop) {
	std::size_t n = 0;
	for (const osl_statement *s = scop->statement; s != nullptr; s = s->next)
		++n;
	return n;
}

int nb_parameters(const osl_scop *scop) {
	if (scop->context == nullptr)
		throw ConversionError("scop has no context");
	if (scop->context->nb_parameters < 0)
		throw ConversionError("scop context has an undefined parameter count");
	return scop->context->nb_parameters;
}

/** The scop's parameter names, generated (`P<i>`) when it has none. */
std::vector<std::string> parameter_names(const osl_scop *scop, int n_param) {
	std::vector<std::string> names;
	const osl_strings *strings = nullptr;
	if (scop->parameters != nullptr && osl_generic_has_URI(scop->parameters, OSL_URI_STRINGS))
		strings = static_cast<const osl_strings *>(scop->parameters->data);
	const int n_names = strings != nullptr ? (int)osl_strings_size(strings) : 0;
	if (strings != nullptr && n_names != n_param)
		throw ConversionError(std::format("scop has {} parameter names for {} parameters", n_names, n_param));
	for (int i = 0; i < n_param; ++i)
		names.push_back(strings != nullptr ? strings->string[i] : std::format("P{}", i));
	if (std::set<std::string>(names.begin(), names.end()).size() != names.size())
		throw ConversionError("scop has duplicate parameter names");
	return names;
}

isl::space make_param_space(isl_ctx *ctx, const osl_scop *scop) {
	const int n_param = nb_parameters(scop);
	const std::vector<std::string> names = parameter_names(scop, n_param);
	isl_space *space = isl_space_params_alloc(ctx, n_param);
	for (int i = 0; i < n_param; ++i)
		space = isl_space_set_dim_name(space, isl_dim_param, i, names[i].c_str());
	return isl::manage(space);
}

/** The body of a statement (its `body` extension, or the body of its `extbody`), or null. */
osl_body_p statement_body(const osl_statement *stmt) {
	auto *body = static_cast<osl_body_p>(osl_generic_lookup(stmt->extension, OSL_URI_BODY));
	if (body == nullptr) {
		auto *extbody = static_cast<osl_extbody_p>(osl_generic_lookup(stmt->extension, OSL_URI_EXTBODY));
		if (extbody != nullptr)
			body = extbody->body;
	}
	return body;
}

/** The iterator names of a statement's body, or none. */
const osl_strings *body_iterators(const osl_statement *stmt) {
	const osl_body *body = statement_body(stmt);
	return body != nullptr ? body->iterators : nullptr;
}

struct StringsDeleter {
	void operator()(osl_strings_p strings) const {
		osl_strings_free(strings);
	}
};
using Strings = std::unique_ptr<osl_strings, StringsDeleter>;

int nb_iterators(const osl_statement *stmt, std::size_t index) {
	if (stmt->domain == nullptr)
		throw ConversionError(std::format("{}: no domain", statement_name(index)));
	if (stmt->domain->nb_output_dims < 0)
		throw ConversionError(std::format("{}: undefined iterator count", statement_name(index)));
	return stmt->domain->nb_output_dims;
}

/** `S_<index>[iterators]`, with the body's iterator names when it has as many. */
isl::space make_domain_space(const isl::space &params, const osl_statement *stmt, std::size_t index) {
	const int n_iter = nb_iterators(stmt, index);
	isl_space *space = isl_space_add_dims(isl_space_set_from_params(params.copy()), isl_dim_set, n_iter);
	space = isl_space_set_tuple_name(space, isl_dim_set, statement_name(index).c_str());
	const osl_strings *iterators = body_iterators(stmt);
	if (iterators != nullptr && (int)osl_strings_size(iterators) == n_iter) {
		for (int i = 0; i < n_iter; ++i)
			space = isl_space_set_dim_name(space, isl_dim_set, i, iterators->string[i]);
	}
	return isl::manage(space);
}

/** The anonymous range of `n` dims, mapped from `domain`. */
isl::space make_map_space(const isl::space &domain, int n) {
	isl_space *range = isl_space_add_dims(isl_space_set_from_params(isl_space_params(domain.copy())), isl_dim_set, n);
	return isl::manage(isl_space_map_from_domain_and_range(domain.copy(), range));
}

/** The scop's arrays (id, name). Without an `arrays` extension, the table is empty. */
std::vector<std::pair<int, std::string>> array_table(const osl_scop *scop) {
	std::vector<std::pair<int, std::string>> table;
	const auto *arrays = static_cast<const osl_arrays *>(osl_generic_lookup(scop->extension, OSL_URI_ARRAYS));
	if (arrays == nullptr)
		return table;
	for (int i = 0; i < arrays->nb_names; ++i) {
		const int id = arrays->id[i];
		const std::string name = arrays->names[i] != nullptr ? arrays->names[i] : "";
		if (name.empty())
			throw ConversionError(std::format("array {} has no name", id));
		for (const auto &[other_id, other_name] : table) {
			if (other_id == id)
				throw ConversionError(std::format("array id {} appears twice", id));
			if (other_name == name)
				throw ConversionError(std::format("array name '{}' appears twice", name));
		}
		table.emplace_back(id, name);
	}
	return table;
}

/** The value of output dim 0 of `map`, which must be the same integer constant everywhere. */
int fixed_array_id(const isl::map &map) {
	isl_val *v = isl_map_plain_get_val_if_fixed(map.get(), isl_dim_out, 0);
	if (v != nullptr && isl_val_is_nan(v) == isl_bool_true) {
		isl_val_free(v);
		isl_map *detected = isl_map_detect_equalities(map.copy());
		v = isl_map_plain_get_val_if_fixed(detected, isl_dim_out, 0);
		isl_map_free(detected);
	}
	isl::val id = isl::manage(v);
	if (id.is_null() || id.is_nan() || !id.is_int())
		throw ConversionError("the array id (output dim 0) is not a fixed integer");
	const long value = id.num_si();
	if (!std::in_range<int>(value) || value <= 0)
		throw ConversionError(std::format("invalid array id {}", value));
	return static_cast<int>(value);
}

std::vector<std::string> scattering_names(const osl_scop *scop) {
	std::vector<std::string> names;
	const auto *scatnames = static_cast<const osl_scatnames *>(osl_generic_lookup(scop->extension, OSL_URI_SCATNAMES));
	if (scatnames != nullptr && scatnames->names != nullptr) {
		for (std::size_t i = 0; i < osl_strings_size(scatnames->names); ++i)
			names.emplace_back(scatnames->names->string[i]);
	}
	return names;
}

int max_scattering_dims(const osl_scop *scop) {
	int n = 0;
	for (const osl_statement *s = scop->statement; s != nullptr; s = s->next) {
		if (s->scattering != nullptr)
			n = std::max(n, s->scattering->nb_output_dims);
	}
	return n;
}

/** Generates the scatnames anew when the scattering dimension count is no longer theirs. */
void refresh_scatnames(osl_scop_p scop) {
	auto *scatnames = static_cast<osl_scatnames_p>(osl_generic_lookup(scop->extension, OSL_URI_SCATNAMES));
	if (scatnames == nullptr)
		return;
	const int n = max_scattering_dims(scop);
	if (scatnames->names != nullptr && (int)osl_strings_size(scatnames->names) == n)
		return;
	osl_generic_remove(&scop->extension, OSL_URI_SCATNAMES);
	osl_scatnames_p fresh = osl_scatnames_malloc();
	fresh->names = osl_strings_generate("t", n);
	osl_generic_add(&scop->extension, osl_generic_shell(fresh, osl_scatnames_interface()));
}

int precision_of(const osl_relation *relation, int fallback) {
	return relation != nullptr ? relation->precision : fallback;
}

int scop_precision(const osl_scop *scop) {
	return scop->context != nullptr ? scop->context->precision : osl_util_get_precision();
}

struct RelationDeleter {
	void operator()(osl_relation_p relation) const {
		osl_relation_free(relation);
	}
};
using Relation = std::unique_ptr<osl_relation, RelationDeleter>;

struct RelationListDeleter {
	void operator()(osl_relation_list_p list) const {
		osl_relation_list_free(list);
	}
};
using RelationList = std::unique_ptr<osl_relation_list, RelationListDeleter>;

/** `map` with its parameters in the order of `params`. Throws if it has others. */
isl::map align_to(isl::map map, const isl::space &params, std::string_view what) {
	map = isl::manage(isl_map_align_params(map.release(), params.copy()));
	if (isl_space_dim(map.space().get(), isl_dim_param) != isl_space_dim(params.get(), isl_dim_param))
		throw ConversionError(std::format("{}: has parameters the scop does not have", what));
	return map;
}

isl::set align_to(isl::set set, const isl::space &params, std::string_view what) {
	set = isl::manage(isl_set_align_params(set.release(), params.copy()));
	if (isl_space_dim(set.space().get(), isl_dim_param) != isl_space_dim(params.get(), isl_dim_param))
		throw ConversionError(std::format("{}: has parameters the scop does not have", what));
	return set;
}

/**
 * Scatterings for each statement of `scop`, from maps whose domains are named `S_<i>`, with
 * `iterators[i]` input dims (the statement's iterator count when `iterators` is empty).
 */
std::vector<Relation> build_scatterings(const osl_scop *scop, const std::vector<isl::map> &maps,
										const std::vector<int> &iterators = {}) {
	std::vector<Relation> relations;
	std::size_t index = 0;
	const int precision = scop_precision(scop);
	for (const osl_statement *stmt = scop->statement; stmt != nullptr; stmt = stmt->next, ++index) {
		const std::string what = std::format("{} scattering", statement_name(index));
		const isl::map &map = maps[index];
		const int n_in = isl_space_dim(map.space().get(), isl_dim_in);
		const int n_iter = iterators.empty() ? nb_iterators(stmt, index) : iterators[index];
		if (n_in != n_iter)
			throw ConversionError(std::format("{}: {} input dims for {} iterators", what, n_in, n_iter));
		relations.emplace_back(guarded(what, [&] {
			return detail::map_to_relation(map.get(), OSL_TYPE_SCATTERING, precision_of(stmt->scattering, precision));
		}));
	}
	return relations;
}

void commit_scatterings(osl_scop_p scop, std::vector<Relation> relations) {
	std::size_t index = 0;
	for (osl_statement_p stmt = scop->statement; stmt != nullptr; stmt = stmt->next, ++index) {
		osl_relation_free(stmt->scattering);
		stmt->scattering = relations[index].release();
	}
	refresh_scatnames(scop);
}

} // namespace

std::string statement_name(std::size_t index) {
	return std::format("{}{}", kStatementPrefix, index);
}

std::optional<std::size_t> parse_statement_name(std::string_view name) {
	if (!name.starts_with(kStatementPrefix))
		return std::nullopt;
	const std::string_view digits = name.substr(kStatementPrefix.size());
	if (digits.empty() || (digits.size() > 1 && digits.front() == '0'))
		return std::nullopt;
	std::size_t index = 0;
	auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), index);
	if (ec != std::errc() || end != digits.data() + digits.size())
		return std::nullopt;
	return index;
}

/* ---------------------------------------------------------------------------------------------- */
/* IslScop                                                                                        */
/* ---------------------------------------------------------------------------------------------- */

struct IslScop::Impl {
	struct Access {
		int type;
		isl::map relation;
	};
	struct Statement {
		isl::set domain;
		isl::map scattering;
		std::vector<Access> accesses;
	};

	isl_ctx *ctx;
	isl::space params;
	isl::set context;
	std::vector<Statement> statements;
	std::vector<std::pair<int, std::string>> arrays;

	Statement &at(std::size_t statement) {
		if (statement >= statements.size())
			throw std::out_of_range(std::format("statement {} out of range ({})", statement, statements.size()));
		return statements[statement];
	}
	const Statement &at(std::size_t statement) const {
		return const_cast<Impl *>(this)->at(statement);
	}
	Access &at(std::size_t statement, std::size_t access) {
		Statement &s = at(statement);
		if (access >= s.accesses.size())
			throw std::out_of_range(
				std::format("access {} of statement {} out of range ({})", access, statement, s.accesses.size()));
		return s.accesses[access];
	}
	const Access &at(std::size_t statement, std::size_t access) const {
		return const_cast<Impl *>(this)->at(statement, access);
	}

	isl::union_map accesses_of(int type) const {
		isl::union_map result = isl::union_map::empty(isl::ctx(ctx));
		for (const Statement &s : statements) {
			const isl::set domain = s.domain.intersect_params(context);
			for (const Access &a : s.accesses) {
				if (a.type == type)
					result = result.unite(isl::union_map(a.relation.intersect_domain(domain)));
			}
		}
		return result;
	}
};

IslScop::IslScop(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
IslScop::IslScop(IslScop &&) noexcept = default;
IslScop &IslScop::operator=(IslScop &&) noexcept = default;
IslScop::~IslScop() = default;

isl_ctx *IslScop::ctx() const {
	return impl_->ctx;
}

__isl_give isl_space *IslScop::param_space() const {
	return impl_->params.copy();
}

__isl_give isl_set *IslScop::context() const {
	return impl_->context.copy();
}

std::size_t IslScop::statement_count() const {
	return impl_->statements.size();
}

std::optional<std::size_t> IslScop::statement_index(std::string_view name) const {
	std::optional<std::size_t> index = parse_statement_name(name);
	if (index && *index < impl_->statements.size())
		return index;
	return std::nullopt;
}

__isl_give isl_set *IslScop::domain(std::size_t statement) const {
	return impl_->at(statement).domain.copy();
}

__isl_give isl_map *IslScop::scattering(std::size_t statement) const {
	return impl_->at(statement).scattering.copy();
}

std::size_t IslScop::access_count(std::size_t statement) const {
	return impl_->at(statement).accesses.size();
}

int IslScop::access_type(std::size_t statement, std::size_t access) const {
	return impl_->at(statement, access).type;
}

__isl_give isl_map *IslScop::access(std::size_t statement, std::size_t access) const {
	return impl_->at(statement, access).relation.copy();
}

void IslScop::set_context(__isl_take isl_set *context) {
	isl::set set = isl::manage(context);
	guarded("set_context", [&] {
		if (set.is_null() || isl_set_is_params(set.get()) != isl_bool_true)
			throw ConversionError("not a parameter set");
		impl_->context = align_to(set, impl_->params, "context");
	});
}

void IslScop::set_domain(std::size_t statement, __isl_take isl_set *domain) {
	isl::set set = isl::manage(domain);
	Impl::Statement &s = impl_->at(statement);
	guarded(std::format("set_domain({})", statement), [&] {
		if (set.is_null())
			throw ConversionError("null set");
		set = align_to(set, impl_->params, "domain");
		if (isl_space_is_equal(set.space().get(), s.domain.space().get()) != isl_bool_true)
			throw ConversionError("not in the space of the domain it replaces");
		s.domain = set;
	});
}

void IslScop::set_scattering(std::size_t statement, __isl_take isl_map *scattering) {
	isl::map map = isl::manage(scattering);
	Impl::Statement &s = impl_->at(statement);
	guarded(std::format("set_scattering({})", statement), [&] {
		if (map.is_null())
			throw ConversionError("null map");
		map = align_to(map, impl_->params, "scattering");
		isl_space *domain = isl_space_domain(isl_map_get_space(map.get()));
		const isl_bool same = isl_space_is_equal(domain, s.domain.space().get());
		isl_space_free(domain);
		if (same != isl_bool_true)
			throw ConversionError("its domain is not the statement's");
		s.scattering = map;
	});
}

void IslScop::set_access(std::size_t statement, std::size_t access, __isl_take isl_map *relation) {
	isl::map map = isl::manage(relation);
	Impl::Access &a = impl_->at(statement, access);
	guarded(std::format("set_access({}, {})", statement, access), [&] {
		if (map.is_null())
			throw ConversionError("null map");
		map = align_to(map, impl_->params, "access");
		if (isl_space_is_equal(map.space().get(), a.relation.space().get()) != isl_bool_true)
			throw ConversionError("not in the space of the access it replaces");
		a.relation = map;
	});
}

void IslScop::set_statement(std::size_t statement, __isl_take isl_set *domain, __isl_take isl_map *scattering,
							std::vector<isl_map *> accesses) {
	isl::set d = isl::manage(domain);
	isl::map sched = isl::manage(scattering);
	std::vector<isl::map> maps;
	for (isl_map *a : accesses)
		maps.push_back(isl::manage(a));
	Impl::Statement &s = impl_->at(statement);
	guarded(std::format("set_statement({})", statement), [&] {
		if (d.is_null() || sched.is_null() || std::ranges::any_of(maps, [](const isl::map &m) { return m.is_null(); }))
			throw ConversionError("null set or map");
		if (maps.size() != s.accesses.size())
			throw ConversionError(std::format("{} accesses for {}", maps.size(), s.accesses.size()));
		d = align_to(d, impl_->params, "domain");
		const char *tuple = isl_set_get_tuple_name(d.get());
		if (tuple == nullptr || tuple != statement_name(statement))
			throw ConversionError(std::format("the domain is not named {}", statement_name(statement)));
		auto same_domain = [&](const isl::map &m) {
			isl_space *space = isl_space_domain(isl_map_get_space(m.get()));
			const isl_bool same = isl_space_is_equal(space, d.space().get());
			isl_space_free(space);
			return same == isl_bool_true;
		};
		sched = align_to(sched, impl_->params, "scattering");
		if (!same_domain(sched))
			throw ConversionError("the scattering's domain is not the new domain");
		for (std::size_t k = 0; k < maps.size(); ++k) {
			maps[k] = align_to(maps[k], impl_->params, "access");
			if (!same_domain(maps[k]))
				throw ConversionError(std::format("access {}: its domain is not the new domain", k));
			isl_space *old_range = isl_space_range(isl_map_get_space(s.accesses[k].relation.get()));
			isl_space *new_range = isl_space_range(isl_map_get_space(maps[k].get()));
			const isl_bool same = isl_space_is_equal(old_range, new_range);
			isl_space_free(old_range);
			isl_space_free(new_range);
			if (same != isl_bool_true)
				throw ConversionError(std::format("access {}: not the array it replaces", k));
		}
		s.domain = d;
		s.scattering = sched;
		for (std::size_t k = 0; k < maps.size(); ++k)
			s.accesses[k].relation = maps[k];
	});
}

__isl_give isl_union_set *IslScop::domains() const {
	return guarded("domains", [&] {
		isl::union_set result = isl::union_set::empty(isl::ctx(impl_->ctx));
		for (const Impl::Statement &s : impl_->statements)
			result = result.unite(isl::union_set(s.domain.intersect_params(impl_->context)));
		return result.release();
	});
}

__isl_give isl_union_map *IslScop::schedule() const {
	return guarded("schedule", [&] {
		isl::union_map result = isl::union_map::empty(isl::ctx(impl_->ctx));
		for (const Impl::Statement &s : impl_->statements)
			result = result.unite(isl::union_map(s.scattering));
		return result.release();
	});
}

__isl_give isl_union_map *IslScop::reads() const {
	return guarded("reads", [&] { return impl_->accesses_of(OSL_TYPE_READ).release(); });
}

__isl_give isl_union_map *IslScop::writes() const {
	return guarded("writes", [&] { return impl_->accesses_of(OSL_TYPE_WRITE).release(); });
}

__isl_give isl_union_map *IslScop::may_writes() const {
	return guarded("may_writes", [&] { return impl_->accesses_of(OSL_TYPE_MAY_WRITE).release(); });
}

std::optional<std::string> IslScop::array_name(int id) const {
	for (const auto &[array_id, name] : impl_->arrays) {
		if (array_id == id)
			return name;
	}
	return std::nullopt;
}

std::optional<int> IslScop::array_id(std::string_view name) const {
	for (const auto &[id, array_name] : impl_->arrays) {
		if (array_name == name)
			return id;
	}
	return std::nullopt;
}

/* ---------------------------------------------------------------------------------------------- */
/* OpenScop -> isl                                                                                */
/* ---------------------------------------------------------------------------------------------- */

IslScop to_isl(isl_ctx *ctx, const osl_scop *scop) {
	if (ctx == nullptr)
		throw ConversionError("to_isl: null isl_ctx");
	if (scop == nullptr)
		throw ConversionError("to_isl: null scop");

	auto impl = std::make_unique<IslScop::Impl>();
	impl->ctx = ctx;
	guarded("scop", [&] {
		impl->params = make_param_space(ctx, scop);
		impl->context = isl::manage(detail::relation_to_params(scop->context, impl->params.copy()));
		impl->arrays = array_table(scop);
	});
	const bool has_array_table = !impl->arrays.empty();
	const std::vector<std::string> scatnames = scattering_names(scop);

	std::size_t index = 0;
	for (const osl_statement *stmt = scop->statement; stmt != nullptr; stmt = stmt->next, ++index) {
		const std::string name = statement_name(index);
		IslScop::Impl::Statement s;
		const isl::space domain_space = guarded(name, [&] { return make_domain_space(impl->params, stmt, index); });
		s.domain = guarded(std::format("{} domain", name),
						   [&] { return isl::manage(detail::relation_to_set(stmt->domain, domain_space.copy())); });

		s.scattering = guarded(std::format("{} scattering", name), [&] {
			if (stmt->scattering == nullptr)
				throw ConversionError("no scattering");
			const int n_scat = stmt->scattering->nb_output_dims;
			isl_space *space = make_map_space(domain_space, n_scat).release();
			if ((int)scatnames.size() >= n_scat) {
				for (int i = 0; i < n_scat; ++i)
					space = isl_space_set_dim_name(space, isl_dim_out, i, scatnames[i].c_str());
			}
			return isl::manage(detail::relation_to_map(stmt->scattering, space));
		});

		std::size_t k = 0;
		for (const osl_relation_list *node = stmt->access; node != nullptr; node = node->next, ++k) {
			const osl_relation *rel = node->elt;
			s.accesses.push_back(guarded(std::format("{} access {}", name, k), [&] {
				if (rel == nullptr)
					throw ConversionError("null relation");
				if (!is_access_type(rel->type))
					throw ConversionError(std::format("type {} is not read, write or may-write", rel->type));
				if (rel->nb_output_dims < 1)
					throw ConversionError("no array id dimension");
				isl::map map = isl::manage(
					detail::relation_to_map(rel, make_map_space(domain_space, rel->nb_output_dims).release()));
				const int id = fixed_array_id(map);
				std::optional<std::string> array = std::nullopt;
				for (const auto &[array_id, array_name] : impl->arrays) {
					if (array_id == id)
						array = array_name;
				}
				if (!array) {
					if (has_array_table)
						throw ConversionError(std::format("array id {} is not in the arrays extension", id));
					array = std::format("A_{}", id);
					impl->arrays.emplace_back(id, *array);
				}
				map = isl::manage(isl_map_project_out(map.release(), isl_dim_out, 0, 1));
				map = isl::manage(isl_map_set_tuple_name(map.release(), isl_dim_out, array->c_str()));
				return IslScop::Impl::Access{.type = rel->type, .relation = map};
			}));
		}
		impl->statements.push_back(std::move(s));
	}
	return IslScop(std::move(impl));
}

/* ---------------------------------------------------------------------------------------------- */
/* isl -> OpenScop                                                                                */
/* ---------------------------------------------------------------------------------------------- */

void to_osl(const IslScop &isl, osl_scop_p scop) {
	if (scop == nullptr)
		throw ConversionError("to_osl: null scop");
	const std::size_t n = count_statements(scop);
	if (n != isl.statement_count())
		throw ConversionError(
			std::format("to_osl: the scop has {} statements, the isl scop {}", n, isl.statement_count()));
	const int precision = scop_precision(scop);

	// Build everything first: the scop changes only once nothing can fail.
	Relation context(guarded("context", [&] {
		isl::set ctx_set = isl::manage(isl.context());
		return detail::params_to_relation(ctx_set.get(), OSL_TYPE_CONTEXT, precision_of(scop->context, precision));
	}));
	if (context->nb_parameters != nb_parameters(scop))
		throw ConversionError("to_osl: the isl scop does not have the scop's parameters");

	std::vector<Relation> domains;
	std::vector<isl::map> scatterings;
	std::vector<RelationList> accesses;
	std::vector<int> iterator_counts;
	std::vector<Strings> new_iterators; // null: the body keeps its iterators
	std::size_t index = 0;
	for (const osl_statement *stmt = scop->statement; stmt != nullptr; stmt = stmt->next, ++index) {
		const std::string name = statement_name(index);
		isl::set domain = isl::manage(isl.domain(index));
		const int n_dim = isl_set_dim(domain.get(), isl_dim_set);
		iterator_counts.push_back(n_dim);
		new_iterators.emplace_back();
		if (n_dim != nb_iterators(stmt, index)) {
			// Other iterators (set_statement()): the body takes the names of the isl domain.
			if (statement_body(stmt) == nullptr)
				throw ConversionError(
					std::format("to_osl: {} has {} iterators, its isl domain {}, and no body to rename", name,
								nb_iterators(stmt, index), n_dim));
			Strings names(osl_strings_malloc());
			for (int d = 0; d < n_dim; ++d) {
				const char *dim = isl_set_get_dim_name(domain.get(), isl_dim_set, d);
				if (dim == nullptr)
					throw ConversionError(std::format("to_osl: {} iterator {} has no name", name, d));
				osl_strings_add(names.get(), dim);
			}
			new_iterators.back() = std::move(names);
		}
		domains.emplace_back(guarded(std::format("{} domain", name), [&] {
			return detail::set_to_relation(domain.get(), OSL_TYPE_DOMAIN, precision_of(stmt->domain, precision));
		}));
		scatterings.push_back(isl::manage(isl.scattering(index)));

		RelationList list;
		osl_relation_list_p tail = nullptr;
		for (std::size_t k = 0; k < isl.access_count(index); ++k) {
			Relation rel(guarded(std::format("{} access {}", name, k), [&] {
				isl::map map = isl::manage(isl.access(index, k));
				const char *array = isl_map_get_tuple_name(map.get(), isl_dim_out);
				const std::optional<int> id = array != nullptr ? isl.array_id(array) : std::nullopt;
				if (!id)
					throw ConversionError(std::format("unknown array '{}'", array != nullptr ? array : ""));
				map = isl::manage(isl_map_insert_dims(map.release(), isl_dim_out, 0, 1));
				map = isl::manage(isl_map_fix_si(map.release(), isl_dim_out, 0, *id));
				return detail::map_to_relation(map.get(), isl.access_type(index, k), precision);
			}));
			osl_relation_list_p node = osl_relation_list_malloc();
			node->elt = rel.release();
			if (!list)
				list.reset(node);
			else
				tail->next = node;
			tail = node;
		}
		accesses.push_back(std::move(list));
	}
	std::vector<Relation> scattering_relations = build_scatterings(scop, scatterings, iterator_counts);

	osl_relation_free(scop->context);
	scop->context = context.release();
	index = 0;
	for (osl_statement_p stmt = scop->statement; stmt != nullptr; stmt = stmt->next, ++index) {
		osl_relation_free(stmt->domain);
		stmt->domain = domains[index].release();
		osl_relation_list_free(stmt->access);
		stmt->access = accesses[index].release();
		if (new_iterators[index]) {
			osl_body_p body = statement_body(stmt);
			osl_strings_free(body->iterators);
			body->iterators = new_iterators[index].release();
		}
	}
	commit_scatterings(scop, std::move(scattering_relations));
}

void apply_schedule(osl_scop_p scop, __isl_keep isl_union_map *schedule) {
	if (scop == nullptr)
		throw ConversionError("apply_schedule: null scop");
	if (schedule == nullptr)
		throw ConversionError("apply_schedule: null schedule");
	const std::size_t n = count_statements(scop);
	isl_ctx *ctx = isl_union_map_get_ctx(schedule);

	std::vector<isl::map> maps(n);
	guarded("apply_schedule", [&] {
		const isl::space params = make_param_space(ctx, scop);
		isl::union_map umap = isl::manage_copy(schedule);
		umap.foreach_map([&](isl::map map) {
			const char *name = isl_map_get_tuple_name(map.get(), isl_dim_in);
			const std::optional<std::size_t> index = name != nullptr ? parse_statement_name(name) : std::nullopt;
			if (!index || *index >= n)
				throw ConversionError(std::format("no statement named '{}'", name != nullptr ? name : ""));
			if (!maps[*index].is_null())
				throw ConversionError(std::format("two maps for {}", name));
			maps[*index] = align_to(map, params, name);
		});
	});
	for (std::size_t i = 0; i < n; ++i) {
		if (maps[i].is_null())
			throw ConversionError(std::format("apply_schedule: no map for {}", statement_name(i)));
	}
	commit_scatterings(scop, build_scatterings(scop, maps));
}

void apply_schedule(osl_scop_p scop, __isl_keep isl_schedule *schedule) {
	if (schedule == nullptr)
		throw ConversionError("apply_schedule: null schedule");
	isl::union_map map = isl::manage(isl_schedule_get_map(schedule));
	if (map.is_null())
		throw ConversionError("apply_schedule: isl_schedule_get_map failed");
	apply_schedule(scop, map.get());
}

} // namespace pesto::ir
