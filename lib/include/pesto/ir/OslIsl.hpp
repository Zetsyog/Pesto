/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <isl/ctx.h>
#include <isl/map.h>
#include <isl/schedule.h>
#include <isl/set.h>
#include <isl/space.h>
#include <isl/union_map.h>
#include <isl/union_set.h>

#include <osl/scop.h>

/**
 * Conversion between OpenScop (`osl_scop`) and isl.
 *
 * Every relation converts exactly: all its constraints (equalities and inequalities), its local
 * dimensions (as existential variables), every part of a union, and integers of any size. In isl,
 * statement i (from 0, in scop order) is named `S_<i>` (statement_name()); its domain is a set
 * `S_<i>[iterators]`, its scattering a map `S_<i>[iterators] -> [scattering]`, and its accesses
 * maps `S_<i>[iterators] -> Array[subscripts]`, with the array named after the scop's `arrays`
 * extension. The array id dimension of OpenScop accesses is not part of the isl maps.
 *
 * OpenScop -> isl -> OpenScop gives back the same scop: the same statements in the same order,
 * the same dimension counts and names, the same accesses (type and order), bodies and extensions
 * kept, and every relation describing the same set. Its rows may differ: isl simplifies them.
 */
namespace pesto::ir {

/** A scop or an isl object that cannot be converted. Its message says which and why. */
class ConversionError : public std::invalid_argument {
  public:
	using std::invalid_argument::invalid_argument;
};

/** The isl name of statement `index`: `S_<index>`. */
std::string statement_name(std::size_t index);

/** The index of a statement named `S_<index>`, or nullopt for any other name. */
std::optional<std::size_t> parse_statement_name(std::string_view name);

/**
 * The isl form of an OpenScop scop: its context, and for each statement its domain, scattering and
 * accesses, in scop order. Built by to_isl(), written back by to_osl().
 *
 * Owns its isl objects. Getters marked `__isl_give` return a copy owned by the caller; setters
 * marked `__isl_take` take ownership of their argument, even when they throw. A statement or
 * access index out of range throws std::out_of_range. Move-only.
 */
class IslScop {
  public:
	IslScop(IslScop &&) noexcept;
	IslScop &operator=(IslScop &&) noexcept;
	~IslScop();

	IslScop(const IslScop &) = delete;
	IslScop &operator=(const IslScop &) = delete;

	/** The context the isl objects live in, as given to to_isl(). */
	isl_ctx *ctx() const;

	/** The parameters, named and ordered as in the scop. */
	__isl_give isl_space *param_space() const;
	/** The constraints on the parameters: a parameter set. */
	__isl_give isl_set *context() const;

	std::size_t statement_count() const;
	/** The index of the statement named `name`, or nullopt if there is none. */
	std::optional<std::size_t> statement_index(std::string_view name) const;

	/** The domain of a statement, as in the scop: not intersected with the context. */
	__isl_give isl_set *domain(std::size_t statement) const;
	__isl_give isl_map *scattering(std::size_t statement) const;
	std::size_t access_count(std::size_t statement) const;
	/** OSL_TYPE_READ, OSL_TYPE_WRITE or OSL_TYPE_MAY_WRITE. */
	int access_type(std::size_t statement, std::size_t access) const;
	/** The access, as in the scop: its domain is not intersected with the statement's domain. */
	__isl_give isl_map *access(std::size_t statement, std::size_t access) const;

	/**
	 * Replace one object. Each must live in the space of the one it replaces (same tuple names,
	 * same dimension counts, same parameters), except a scattering, whose range may have any number
	 * of dimensions. Throws ConversionError otherwise.
	 */
	void set_context(__isl_take isl_set *context);
	void set_domain(std::size_t statement, __isl_take isl_set *domain);
	void set_scattering(std::size_t statement, __isl_take isl_map *scattering);
	void set_access(std::size_t statement, std::size_t access, __isl_take isl_map *relation);

	/**
	 * Replaces the domain, scattering and accesses of a statement at once, in a space that may
	 * differ from the old one: other iterators. The domain stays named `S_<statement>`; the
	 * scattering and the accesses map from it; the accesses keep their count, order, types and
	 * arrays. to_osl() then gives the statement's body the domain's dim names as iterators.
	 * Throws ConversionError otherwise.
	 */
	void set_statement(std::size_t statement, __isl_take isl_set *domain, __isl_take isl_map *scattering,
					   std::vector<isl_map *> accesses);

	/** The domains of all statements, each intersected with the context. */
	__isl_give isl_union_set *domains() const;
	/** The scatterings of all statements. */
	__isl_give isl_union_map *schedule() const;
	/** The accesses of each type, each restricted to its statement's domain within the context. */
	__isl_give isl_union_map *reads() const;
	__isl_give isl_union_map *writes() const;
	__isl_give isl_union_map *may_writes() const;

	/** The isl name of the array with OpenScop id `id`, or nullopt if the scop has none. */
	std::optional<std::string> array_name(int id) const;
	/** The OpenScop id of the array named `name` in isl, or nullopt if the scop has none. */
	std::optional<int> array_id(std::string_view name) const;

  private:
	struct Impl;
	explicit IslScop(std::unique_ptr<Impl> impl);
	friend IslScop to_isl(isl_ctx *ctx, const osl_scop *scop);

	std::unique_ptr<Impl> impl_;
};

/**
 * Converts `scop`, which is only read. The isl objects are built in `ctx`, which must outlive the
 * result. Throws ConversionError on a malformed scop: a relation whose columns do not match its
 * dimensions, dimensions that do not match the statement's, an access without a fixed array id.
 */
IslScop to_isl(isl_ctx *ctx, const osl_scop *scop);

/**
 * Writes `isl` back into `scop`: its context, and the domain, scattering and accesses of each
 * statement. Bodies and extensions stay, except the iterators of a statement whose isl domain has
 * other dims (IslScop::set_statement()): its body takes their names. `scop` must be the scop
 * `isl` comes from, or one with the same statements: throws ConversionError otherwise, and then
 * leaves `scop` as it was. When the scattering dimension count changes, the `scatnames` extension is generated anew.
 */
void to_osl(const IslScop &isl, osl_scop_p scop);

/**
 * Replaces the scattering of each statement of `scop` by its map in `schedule`, whose domains are
 * named `S_<i>`. `schedule` is only read. Throws ConversionError, and leaves `scop` as it was, when
 * `schedule` misses a statement, names one `scop` does not have, or gives one a map whose domain
 * does not match its iterators. When the scattering dimension count changes, the `scatnames`
 * extension is generated anew.
 */
void apply_schedule(osl_scop_p scop, __isl_keep isl_union_map *schedule);

/** As above, with the map of `schedule` (isl_schedule_get_map()). */
void apply_schedule(osl_scop_p scop, __isl_keep isl_schedule *schedule);

} // namespace pesto::ir
