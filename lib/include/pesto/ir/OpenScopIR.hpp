/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <string_view>

#include <osl/scop.h>

#include <pesto/ir/IR.hpp>

namespace pesto::ir {

/** An OpenScop program (`osl_scop`), the IR of the scheduling passes. */
class OpenScopIR : public IR {
  public:
	static constexpr std::string_view kId = "openscop";

	/** Takes ownership of `owned`, freed with osl_scop_free() unless release()d. */
	explicit OpenScopIR(osl_scop_p owned) : scop_(owned) {}

	std::string_view id() const override {
		return kId;
	}

	/** The scop, still owned by this IR. A pass may change it in place. */
	osl_scop_p scop() {
		return scop_.get();
	}
	const osl_scop *scop() const {
		return scop_.get();
	}

	/** Gives up ownership: the caller frees the returned scop with osl_scop_free(). */
	osl_scop_p release() {
		return scop_.release();
	}

  private:
	struct ScopDeleter {
		void operator()(osl_scop_p scop) const {
			osl_scop_free(scop);
		}
	};
	std::unique_ptr<osl_scop, ScopDeleter> scop_;
};

} // namespace pesto::ir
