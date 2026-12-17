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
 * A file written next to the output that emit_source() does not include on its own: the
 * generated code refers to it where it needs it (as the trahrhe and maxcut headers of TpzTilingPass).
 */
class SideSourceFile : public IByProduct {
  public:
	explicit SideSourceFile(std::filesystem::path path);

	std::filesystem::path path() const override;

  private:
	std::filesystem::path path_;
};

} // namespace pesto::byproduct
