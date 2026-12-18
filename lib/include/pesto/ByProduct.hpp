/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <filesystem>

namespace pesto {

/**
 * A file a pass wrote, recorded in the bundle (Bundle::add_byproduct()), so that the caller can
 * find it with Bundle::byproducts_of<T>(). The types are in <pesto/byproduct/>.
 */
class IByProduct {
  public:
	virtual ~IByProduct() = default;
	/** Where the file is. */
	virtual std::filesystem::path path() const = 0;
};

} // namespace pesto
