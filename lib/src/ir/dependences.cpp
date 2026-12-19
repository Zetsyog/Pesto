/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "ir/dependences.hpp"

#include <algorithm>
#include <vector>

#include "ir/isl_cpp.hpp"

namespace pesto::ir::detail {

__isl_give isl_union_map *pad_schedule(__isl_take isl_union_map *schedule) {
	isl::union_map in = isl::manage(schedule);
	if (in.is_null())
		throw ConversionError("pad_schedule: null schedule");
	try {
		std::vector<isl::map> maps;
		in.foreach_map([&](isl::map m) { maps.push_back(std::move(m)); });
		isl_size longest = 0;
		for (const isl::map &m : maps)
			longest = std::max(longest, isl_map_dim(m.get(), isl_dim_out));

		isl::union_map out = isl::manage(isl_union_map_empty(isl_union_map_get_space(in.get())));
		for (const isl::map &m : maps) {
			const isl_size n = isl_map_dim(m.get(), isl_dim_out);
			isl_map *padded = isl_map_add_dims(m.copy(), isl_dim_out, longest - n);
			for (isl_size d = n; d < longest; ++d)
				padded = isl_map_fix_si(padded, isl_dim_out, d, 0);
			padded = isl_map_reset_tuple_id(padded, isl_dim_out);
			out = out.unite(isl::union_map(isl::manage(padded)));
		}
		return out.release();
	} catch (const isl::exception &e) {
		throw ConversionError(std::string("pad_schedule: ") + e.what());
	}
}

__isl_give isl_union_map *memory_dependences(const IslScop &scop, __isl_keep isl_union_map *schedule) {
	isl::union_map sched = isl::manage(pad_schedule(isl_union_map_copy(schedule)));
	try {
		isl::union_map reads = isl::manage(scop.reads());
		isl::union_map writes = isl::manage(scop.writes()).unite(isl::manage(scop.may_writes()));

		// Pairs of accesses to the same element, at least one a write.
		isl::union_map wr = writes.apply_range(reads.reverse());
		isl::union_map rw = reads.apply_range(writes.reverse());
		isl::union_map ww = writes.apply_range(writes.reverse());
		isl::union_map conflict = wr.unite(rw).unite(ww);

		// Kept in the order of the schedule.
		isl::union_map before = isl::manage(isl_union_map_lex_lt_union_map(sched.copy(), sched.copy()));
		return conflict.intersect(before).coalesce().release();
	} catch (const isl::exception &e) {
		throw ConversionError(std::string("memory_dependences: ") + e.what());
	}
}

} // namespace pesto::ir::detail
