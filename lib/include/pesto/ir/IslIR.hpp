/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <isl/ctx.h>
#include <isl/schedule.h>
#include <isl/union_map.h>

#include <osl/scop.h>

#include <pesto/ir/IR.hpp>
#include <pesto/ir/OslIsl.hpp>

namespace pesto::ir {

/**
 * The isl IR: the statements of a scop in isl (an IslScop: context, domains, accesses), their
 * dependences, and a schedule tree that follows the schedule contract (doc/schedule-contract.md).
 * Passes that schedule, tile or generate code with isl work on it; the to-isl and to-openscop
 * passes convert from and to OpenScopIR.
 *
 * It keeps the OpenScop scop it was built from, for what isl does not hold: statement bodies,
 * array names, extensions. Owns its isl_ctx: every isl object it returns lives in it.
 */
class IslIR : public IR {
  public:
	static constexpr std::string_view kId = "isl";

	/**
	 * Builds the IR of `owned`, which it takes, even when it throws: the statements in isl, with
	 * the tile dims Pluto adds to domains folded into the schedule, the dependences of the
	 * scatterings' order, and the schedule tree of the scatterings. Throws ConversionError when
	 * the scop cannot be converted.
	 */
	explicit IslIR(osl_scop_p owned);
	~IslIR() override;

	IslIR(const IslIR &) = delete;
	IslIR &operator=(const IslIR &) = delete;

	std::string_view id() const override {
		return kId;
	}

	isl_ctx *ctx() const;

	/** The statements in isl. A pass may change them (IslScop's setters). */
	IslScop &scop();
	const IslScop &scop() const;

	/** The OpenScop scop the IR was built from. Its relations are not kept in step with scop(). */
	const osl_scop *source() const;

	/** The schedule tree, still owned by the IR. */
	__isl_keep isl_schedule *schedule() const;
	/** Replaces the schedule tree; takes `schedule`. It must cover the domains of scop(). */
	void set_schedule(__isl_take isl_schedule *schedule);

	/**
	 * The dependences of the program, as the IR was built: memory-based (pairs of instances that
	 * touch the same element, one of them writing), in the order of the original scatterings. They
	 * do not change with set_schedule(): a legal schedule respects them. A copy, owned by the
	 * caller.
	 */
	__isl_give isl_union_map *dependences() const;

	/**
	 * Writes the IR back into its OpenScop scop and gives it up: the statements (IslScop), the
	 * scatterings of the schedule tree, and a `loop` extension for its parallel loops (the
	 * outermost coincident member of each band, as Pluto's). The IR holds no scop afterwards: its
	 * only use left is its destruction. Throws ConversionError, and keeps the scop, on failure.
	 */
	osl_scop_p release_openscop();

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

/**
 * What in `ir` breaks the schedule contract (doc/schedule-contract.md), one message each: none
 * means it holds.
 */
std::vector<std::string> check_schedule_contract(const IslIR &ir);

} // namespace pesto::ir
