/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <iostream>

#include <isl/set.h>

#include <cloog/cloog.h>

#include <pesto/log/logging.hpp>
#include <pesto/pass/ParamTilingPass.hpp>

namespace pesto::ptile {

struct TilingData;
struct StmtGroup;

// The tiling options, under short names.
using TilingType = pass::ParamTilingPass::TilingType;
using BoundComputeMethod = pass::ParamTilingPass::BoundComputeMethod;
using BoundCorrectionStrategy = pass::ParamTilingPass::BoundCorrectionStrategy;
using VolumeCheckStrategy = pass::ParamTilingPass::VolumeCheckStrategy;

class NameHelper {
  public:
	NameHelper(int depth, std::string outer_for_it, std::string inner_for_it);
	virtual ~NameHelper();

	void set_separator(std::string sep);
	void set_prefix(std::string prefix);
	std::string get_prefix_str();

	std::string &get_separator();
	std::string &get_prefix();

	std::string outer_for_lb_name();
	std::string outer_for_ub_name();
	std::string inner_for_lb_name();
	std::string inner_for_ub_name();
	std::string div_name();
	std::string target_vol_name();
	std::string pc_max_name();
	std::string ehrhart_fn_name();
	std::string ehrhart_max_fn_name();
	std::string trahrhe_fn_name();
	std::string trahrhe_iterator_name();
	std::string tile_array_name();
	std::string schedule_name();

	std::string inner_for_iterator_name();

  private:
	int depth_;
	std::string sep_;
	std::string prefix_;
	std::string outer_for_it_;
	std::string inner_for_it_;
};

enum class StmtType {
	kHead,
	kBody,
};

class ParamTilingCodegen {
  public:
	ParamTilingCodegen(StmtGroup &group, TilingData &data, int nest_id, __isl_take isl_set *inner_domain);
	~ParamTilingCodegen();

	void gen_stmt(std::ostream &os, StmtType type);

	void set_endline(std::string endline);

	void set_tiling_type(TilingType type);
	void set_bound_compute_method(BoundComputeMethod method);
	void set_bound_correction_strategy(BoundCorrectionStrategy strategy);
	void set_volume_check_strategy(VolumeCheckStrategy strategy);
	void set_volume_check_threshold(std::string threshold);

	void gen_schedule_header_file(std::ostream &os);

  private:
	std::shared_ptr<spdlog::logger> logger_;

	StmtGroup &group_;
	TilingData &data_;
	TilingType tiling_type_;
	struct clast_for &outer_for_;
	std::size_t tiling_depth_;
	isl_set *inner_domain_;

	BoundComputeMethod bound_compute_method_;
	std::string endline_;
	BoundCorrectionStrategy bound_correction_strategy_;
	VolumeCheckStrategy volume_check_strategy_;
	std::string volume_check_threshold_;

	NameHelper &name_helper_;
	NameHelper &trahrhe_name_helper_;

	/** Tiling data (owned or borrowed) enclosing this group at the given depth, or nullptr. */
	TilingData *find_tiling_data_at_depth(std::size_t depth) const;

	void gen_stmt_rectangular(std::ostream &os, StmtType type);
	void gen_stmt_algebraic(std::ostream &os, StmtType type);
	void gen_stmt_scheduled(std::ostream &os, StmtType type);

	void gen_header_stmt_algebraic(std::ostream &os);
	void gen_body_stmt_algebraic(std::ostream &os);

	void gen_header_stmt_rectangular(std::ostream &os);
	void gen_body_stmt_rectangular(std::ostream &os);

	void gen_header_stmt_scheduled(std::ostream &os);
	void gen_body_stmt_scheduled(std::ostream &os);
};
} // namespace pesto::ptile
