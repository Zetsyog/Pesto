/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <initializer_list>

#include <pluto/pluto.h>

#include <osl/osl.h>

namespace pesto {

/**
 * A class that wraps the Pluto polyhedral compiler
 */
class PlutoWrapper {
  public:
	PlutoWrapper();
	~PlutoWrapper();

	// It owns its PlutoContext.
	PlutoWrapper(const PlutoWrapper &) = delete;
	PlutoWrapper &operator=(const PlutoWrapper &) = delete;

	PlutoWrapper &tile(bool should_tile);
	PlutoWrapper &diamond_tile(bool should_diamond_tile);
	PlutoWrapper &parallel(bool is_parallel);
	PlutoWrapper &prevector(bool should_prevector);
	PlutoWrapper &unroll_jam(bool should_unroll_jam);
	PlutoWrapper &identity(bool should_use_identity);
	PlutoWrapper &isl_dep(bool should_use_isl_dep);
	PlutoWrapper &silent(bool is_silent);
	PlutoWrapper &quiet(bool is_quiet);
	PlutoWrapper &debug(bool is_debug_on);
	PlutoWrapper &more_debug(bool is_more_debug_on);

	/* Tile size utility */
	PlutoWrapper &set_tile_sizes(std::initializer_list<int> sizes);
	PlutoWrapper &set_tile_sizes(std::vector<int> sizes);
	PlutoWrapper &push_tile_size(int size);

	/**
	 * Run the Pluto polyhedral compiler on a given scop
	 * Optimisations are applied in place
	 * @param scop
	 */
	void run(osl_scop_p scop);

	/**
	 * Let the user access the C Pluto context
	 * @return PlutoContext
	 */
	PlutoContext &get_context();

	/**
	 * Let the user access the C Pluto options
	 * @return PlutoOptions
	 */
	PlutoOptions &get_options();

  private:
	PlutoContext *context_;
};

} // namespace pesto
