/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/ir/IslIR.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <format>
#include <optional>

#include <isl/schedule.h>
#include <isl/union_set.h>

#include <cloog/cloog.h>

#include <osl/extensions/loop.h>
#include <osl/extensions/scatnames.h>
#include <osl/generic.h>
#include <osl/statement.h>
#include <osl/strings.h>

#include "ir/dependences.hpp"
#include "ir/schedule_tree.hpp"

namespace pesto::ir {

namespace {

struct CtxDeleter {
	void operator()(isl_ctx *ctx) const {
		isl_ctx_free(ctx);
	}
};
struct ScopDeleter {
	void operator()(osl_scop_p scop) const {
		osl_scop_free(scop);
	}
};
struct ScheduleDeleter {
	void operator()(isl_schedule *schedule) const {
		isl_schedule_free(schedule);
	}
};
struct UnionMapDeleter {
	void operator()(isl_union_map *map) const {
		isl_union_map_free(map);
	}
};

/** The scattering names of `scop`, generated ("c1", "c2", ...) when it has none. */
std::vector<std::string> ensure_scatnames(osl_scop_p scop) {
	int n = 0;
	for (osl_statement_p s = scop->statement; s != nullptr; s = s->next)
		n = std::max(n, s->scattering->nb_output_dims);
	auto *scatnames = static_cast<osl_scatnames_p>(osl_generic_lookup(scop->extension, OSL_URI_SCATNAMES));
	if (scatnames == nullptr || scatnames->names == nullptr || (int)osl_strings_size(scatnames->names) < n) {
		if (scatnames != nullptr)
			osl_generic_remove(&scop->extension, OSL_URI_SCATNAMES);
		scatnames = osl_scatnames_malloc();
		scatnames->names = osl_strings_generate("c", n);
		osl_generic_add(&scop->extension, osl_generic_shell(scatnames, osl_scatnames_interface()));
	}
	std::vector<std::string> names;
	for (std::size_t i = 0; i < osl_strings_size(scatnames->names); ++i)
		names.emplace_back(scatnames->names->string[i]);
	return names;
}

/** Replaces the `loop` extension of `scop` by one entry per loop of `loops`. */
void write_loops(osl_scop_p scop, const std::vector<detail::ParallelLoop> &loops) {
	if (osl_generic_lookup(scop->extension, OSL_URI_LOOP) != nullptr)
		osl_generic_remove(&scop->extension, OSL_URI_LOOP);
	if (loops.empty())
		return;
	const std::vector<std::string> names = ensure_scatnames(scop);
	std::vector<int> depth; // scattering dims of each statement
	for (osl_statement_p s = scop->statement; s != nullptr; s = s->next)
		depth.push_back(s->scattering->nb_output_dims);

	osl_loop_p head = nullptr;
	for (const detail::ParallelLoop &loop : loops) {
		if (loop.dim >= names.size() || loop.statements.empty())
			continue;
		int deepest = 0;
		for (std::size_t i : loop.statements)
			deepest = std::max(deepest, depth[i]);
		std::string privates;
		for (int d = (int)loop.dim + 1; d < deepest; ++d)
			privates += (privates.empty() ? "" : ",") + names[d];

		osl_loop_p entry = osl_loop_malloc();
		entry->iter = strdup(names[loop.dim].c_str());
		entry->nb_stmts = loop.statements.size();
		entry->stmt_ids = static_cast<int *>(malloc(loop.statements.size() * sizeof(int)));
		for (std::size_t k = 0; k < loop.statements.size(); ++k)
			entry->stmt_ids[k] = (int)loop.statements[k] + 1;
		entry->private_vars = strdup(privates.c_str());
		entry->directive = CLAST_PARALLEL_OMP;
		osl_loop_add(entry, &head);
	}
	if (head != nullptr)
		osl_generic_add(&scop->extension, osl_generic_shell(head, osl_loop_interface()));
}

} // namespace

struct IslIR::Impl {
	// Declared first, destroyed last: every isl object below lives in it.
	std::unique_ptr<isl_ctx, CtxDeleter> ctx{isl_ctx_alloc()};
	std::unique_ptr<osl_scop, ScopDeleter> source;
	std::optional<IslScop> scop;
	std::unique_ptr<isl_union_map, UnionMapDeleter> dependences;
	std::unique_ptr<isl_schedule, ScheduleDeleter> schedule;
};

IslIR::IslIR(osl_scop_p owned) : impl_(std::make_unique<Impl>()) {
	impl_->source.reset(owned);
	if (owned == nullptr)
		throw ConversionError("IslIR: null scop");
	impl_->scop.emplace(to_isl(impl_->ctx.get(), owned));
	detail::fold_tile_dims(*impl_->scop, owned);

	isl_union_map *order = impl_->scop->schedule();
	isl_union_map *deps = nullptr;
	try {
		deps = detail::memory_dependences(*impl_->scop, order);
	} catch (...) {
		isl_union_map_free(order);
		throw;
	}
	isl_union_map_free(order);
	impl_->dependences.reset(deps);
	impl_->schedule.reset(detail::build_schedule_tree(*impl_->scop, deps));
}

IslIR::~IslIR() = default;

isl_ctx *IslIR::ctx() const {
	return impl_->ctx.get();
}

IslScop &IslIR::scop() {
	return *impl_->scop;
}

const IslScop &IslIR::scop() const {
	return *impl_->scop;
}

const osl_scop *IslIR::source() const {
	return impl_->source.get();
}

__isl_keep isl_schedule *IslIR::schedule() const {
	return impl_->schedule.get();
}

void IslIR::set_schedule(__isl_take isl_schedule *schedule) {
	std::unique_ptr<isl_schedule, ScheduleDeleter> owned(schedule);
	if (!owned)
		throw ConversionError("IslIR::set_schedule: null schedule");
	isl_union_set *covered = isl_schedule_get_domain(owned.get());
	isl_union_set *expected = impl_->scop->domains();
	const isl_bool same = isl_union_set_is_equal(covered, expected);
	isl_union_set_free(covered);
	isl_union_set_free(expected);
	if (same != isl_bool_true)
		throw ConversionError("IslIR::set_schedule: the schedule does not cover the statement domains");
	impl_->schedule = std::move(owned);
}

__isl_give isl_union_map *IslIR::dependences() const {
	return isl_union_map_copy(impl_->dependences.get());
}

osl_scop_p IslIR::release_openscop() {
	if (!impl_->source)
		throw ConversionError("IslIR::release_openscop: the scop was already released");
	// Work on a copy: on failure, the IR keeps its scop as it was.
	std::unique_ptr<osl_scop, ScopDeleter> result(osl_scop_clone(impl_->source.get()));
	to_osl(*impl_->scop, result.get());
	apply_schedule(result.get(), impl_->schedule.get());
	write_loops(result.get(), detail::parallel_loops(impl_->schedule.get()));
	impl_->source.reset();
	return result.release();
}

std::vector<std::string> check_schedule_contract(const IslIR &ir) {
	isl_union_map *deps = ir.dependences();
	std::vector<std::string> violations = detail::check_contract(ir.scop(), ir.schedule(), deps);
	isl_union_map_free(deps);
	return violations;
}

} // namespace pesto::ir
