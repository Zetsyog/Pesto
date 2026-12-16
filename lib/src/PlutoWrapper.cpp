/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pluto/osl_pluto.h>
#include <pluto/pluto.h>
#include <pluto/pluto_internal.h>
#include <pluto/program.h>

#include <pesto/PlutoWrapper.hpp>

#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace pesto;

PlutoWrapper::PlutoWrapper() {
	this->context_ = pluto_context_alloc();
	this->set_tile_sizes({32, 32, 32});
}

PlutoWrapper::~PlutoWrapper() {
	pluto_context_free(context_);
}

void PlutoWrapper::run(osl_scop_p scop) {
	// Pluto's OSL importer exits the process on these relations. Reject them
	// at the library boundary so callers get an actionable, catchable error.
	auto check = [](osl_relation_p relation) {
		for (; relation; relation = relation->next) {
			if (relation->nb_local_dims > 0) {
				throw std::invalid_argument(
					"Pluto does not support local dimensions (including non-unit loop strides)");
			}
		}
	};
	for (auto *stmt = scop->statement; stmt; stmt = stmt->next) {
		check(stmt->domain);
		check(stmt->scattering);
		for (auto *access = stmt->access; access; access = access->next)
			check(access->elt);
	}
	pluto_options_validate(context_->options);
	// TODO: should be this done in place, or should we create a new scop?
	PlutoProg *pluto_prog = osl_scop_to_pluto_prog(scop, context_);
	pluto_schedule_prog(pluto_prog);
	pluto_populate_scop(scop, pluto_prog, context_);

	pluto_prog_free(pluto_prog);
}

PlutoWrapper &PlutoWrapper::tile(bool should_tile) {
	get_options().tile = should_tile;
	return *this;
}

PlutoWrapper &PlutoWrapper::diamond_tile(bool should_diamond_tile) {
	get_options().diamondtile = should_diamond_tile;
	return *this;
}

PlutoWrapper &PlutoWrapper::parallel(bool is_parallel) {
	get_options().parallel = is_parallel;
	return *this;
}

PlutoWrapper &PlutoWrapper::prevector(bool should_prevector) {
	get_options().prevector = should_prevector;
	return *this;
}

PlutoWrapper &PlutoWrapper::unroll_jam(bool should_unroll_jam) {
	get_options().unrolljam = should_unroll_jam;
	return *this;
}

PlutoWrapper &PlutoWrapper::identity(bool should_use_identity) {
	get_options().identity = should_use_identity;
	return *this;
}

PlutoWrapper &PlutoWrapper::isl_dep(bool should_use_isl_dep) {
	get_options().isldep = should_use_isl_dep;
	return *this;
}

PlutoWrapper &PlutoWrapper::silent(bool is_silent) {
	get_options().silent = is_silent;
	return *this;
}

PlutoWrapper &PlutoWrapper::quiet(bool is_quiet) {
	get_options().quiet = is_quiet;
	return *this;
}

PlutoWrapper &PlutoWrapper::debug(bool is_debug_on) {
	get_options().debug = is_debug_on;
	return *this;
}

PlutoWrapper &PlutoWrapper::more_debug(bool is_more_debug_on) {
	get_options().moredebug = is_more_debug_on;
	return *this;
}

PlutoContext &PlutoWrapper::get_context() {
	return *context_;
}

PlutoOptions &PlutoWrapper::get_options() {
	return *(context_->options);
}

PlutoWrapper &PlutoWrapper::set_tile_sizes(std::initializer_list<int> sizes) {
	return set_tile_sizes(std::vector<int>(sizes));
}

PlutoWrapper &PlutoWrapper::set_tile_sizes(std::vector<int> sizes) {
	if (sizes.empty() || std::any_of(sizes.begin(), sizes.end(), [](int size) { return size <= 0; })) {
		throw std::invalid_argument("Tile sizes must be a nonempty list of strictly positive integers");
	}
	if (get_options().tile_sizes != nullptr) {
		free(get_options().tile_sizes);
	}
	get_options().tile_sizes_len = sizes.size();
	get_options().tile_sizes = (int *)malloc(get_options().tile_sizes_len * sizeof(int));
	std::copy(sizes.begin(), sizes.end(), get_options().tile_sizes);
	return *this;
}

PlutoWrapper &PlutoWrapper::push_tile_size(int size) {
	if (size <= 0) {
		throw std::invalid_argument("Tile sizes must be strictly positive integers");
	}
	get_options().tile_sizes_len += 1;
	get_options().tile_sizes = (int *)realloc(get_options().tile_sizes, get_options().tile_sizes_len * sizeof(int));
	get_options().tile_sizes[get_options().tile_sizes_len - 1] = size;
	return *this;
}
