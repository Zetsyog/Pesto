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
 * A header written next to the output that the generated code needs: emit_source() includes
 * it at the top of the output, by file name.
 */
class HeaderFile : public IByProduct {
  public:
	explicit HeaderFile(std::filesystem::path path);

	std::filesystem::path path() const override;

  private:
	std::filesystem::path path_;
};

} // namespace pesto::byproduct
