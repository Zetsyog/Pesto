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

class SideSourceFile : public IByProduct {
  public:
	bool should_run_preprocessor;

	SideSourceFile(std::filesystem::path path);
	virtual ~SideSourceFile() = default;
	virtual std::filesystem::path path() const;

  private:
	std::filesystem::path path_;
};

} // namespace pesto::byproduct
