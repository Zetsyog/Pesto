/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <filesystem>

#include <pesto/ByProduct.hpp>

namespace pesto::byproduct {

/**
 * The generated code of a code generation pass (CloogCodegenPass), in a temporary file that
 * emit_source() puts in place of the scop.
 */
class OutputSourceFile : public IByProduct {
  public:
	explicit OutputSourceFile(std::filesystem::path path);

	std::filesystem::path path() const override;

  private:
	std::filesystem::path path_;
};

} // namespace pesto::byproduct
