/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <algorithm>
#include <stdlib.h>
#include <string.h>

#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <isl/aff.h>
#include <isl/set.h>

#include "ptile/ParamTilingCodegen.hpp"
#include "ptile/StmtGroup.hpp"
#include <pesto/pass/ParamTilingPass.hpp>
#include <pesto/support/clast.h>
#include <pesto/version.hpp>

#include "schedule_template.inc"

namespace {
void indent_tabs(std::ostream &os, int n) {
	for (int i = 0; i < n; ++i) {
		os << "\t";
	}
}
} // namespace

using namespace pesto::ptile;
using namespace pesto::pass;

ParamTilingCodegen::ParamTilingCodegen(StmtGroup &group, TilingData &data, int nest_id,
									   __isl_take isl_set *inner_domain)
	: group_(group)
	, data_(data)
	, tiling_type_(ParamTilingType::kAlgebraic)
	, outer_for_(*data.outer_for)
	, tiling_depth_(data.tiling_depth)
	, inner_domain_(nullptr)
	, bound_compute_method_(BoundComputeMethod::kFillLast)
	, endline_(std::string("\\\n"))
	, bound_correction_strategy_(BoundCorrectionStrategy::kNoCorrection)
	, volume_check_strategy_(VolumeCheckStrategy::kNoCheck)
	, volume_check_threshold_("")
	, name_helper_(*data.name_helper)
	, trahrhe_name_helper_(*data.trahrhe_name_helper) {
	(void)nest_id;
	this->inner_domain_ = isl_set_copy(inner_domain);
	isl_set_free(inner_domain);
	this->inner_domain_ = isl_set_copy(inner_domain);
	isl_set_free(inner_domain);

	// The granularity floor is one column of the level being cut: a slice thinner
	// than a column cannot be split cleanly, the column being the granularity of
	// the partition. That is the _Ehrhart_max of the next level, which fixes this
	// one to width 1 and counts what lies below. When this level is the innermost
	// of its group a column is a single point, so the floor is 1 and the check is
	// vacuous — where DIV0 * 1000 was an arbitrary constant.
	{
		TilingData *next = this->find_tiling_data_at_depth(this->tiling_depth_ + 1);
		if (next == nullptr) {
			this->volume_check_threshold_ = "1";
		} else {
			std::string param_list;
			isl_size npar = isl_set_dim(this->inner_domain_, isl_dim_param);
			for (isl_size i = 0; i < npar; i += 1) {
				if (i != 0)
					param_list += ", ";
				param_list += isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
			}
			this->volume_check_threshold_ = next->trahrhe_name_helper->ehrhart_max_fn_name() + "(" + param_list + ")";
		}
	}

	this->logger_ = pesto::log::get_logger("param-tiling-codegen");
	this->logger_ = pesto::log::get_logger("param-tiling-codegen");
}

pesto::ptile::TilingData *ParamTilingCodegen::find_tiling_data_at_depth(std::size_t depth) const {
	// Borrowed levels count too: a group may own only inner levels of a tile
	// loop nest whose outer levels are shared with (and owned by) another group.
	for (TilingData *d : this->group_.all_tiling_data()) {
		if (static_cast<std::size_t>(d->tiling_depth) == depth) {
			return d;
		}
	}
	return nullptr;
}

ParamTilingCodegen::~ParamTilingCodegen() {
	isl_set_free(this->inner_domain_);
	this->inner_domain_ = nullptr;
}

void ParamTilingCodegen::set_tiling_type(pesto::pass::ParamTilingType type) {
	this->tiling_type_ = type;
}

void ParamTilingCodegen::set_bound_compute_method(BoundComputeMethod method) {
	this->bound_compute_method_ = method;
}
void ParamTilingCodegen::set_bound_correction_strategy(BoundCorrectionStrategy strategy) {
	this->bound_correction_strategy_ = strategy;
}
void ParamTilingCodegen::set_volume_check_strategy(VolumeCheckStrategy strategy) {
	this->volume_check_strategy_ = strategy;
}

void ParamTilingCodegen::gen_stmt(std::ostream &os, StmtType type) {
	switch (this->tiling_type_) {
	case pesto::pass::ParamTilingType::kRectangular:
		this->gen_stmt_rectangular(os, type);
		break;
	case pesto::pass::ParamTilingType::kAlgebraic:
		this->gen_stmt_algebraic(os, type);
		break;
	case pesto::pass::ParamTilingType::kScheduled:
		this->gen_stmt_scheduled(os, type);
		break;
	case pesto::pass::ParamTilingType::kLastDimRect: {
		int outer_depth = pesto_clast_for_depth(&group_.outermost_for->stmt, group_.first_inner_for);
		int inner_depth = pesto_clast_for_depth(&group_.outermost_for->stmt, data_.inner_for);
		int max_depth = 0;
		for (auto &d : this->group_.tiling_data) {
			int depth = pesto_clast_for_depth(&group_.outermost_for->stmt, d->inner_for) - outer_depth;
			if (depth > max_depth) {
				max_depth = depth;
			}
		}
		int current_depth = inner_depth - outer_depth;
		if (current_depth == max_depth && !data_.outer_for->parallel) {
			this->gen_stmt_rectangular(os, type);
		} else {
			if (current_depth == max_depth && data_.outer_for->parallel &&
				type == StmtType::kBody) { // only warn once for the body statement
				this->logger_->warn("last-dim-rect tiling type is asked, but the innermost loop is tiled by a parallel "
									"loop. Algebraic tiling will be used instead.");
			}
			this->gen_stmt_algebraic(os, type);
		}
		break;
	}

	default:
		this->logger_->error("Unknown tiling type");
	}
}

void ParamTilingCodegen::gen_stmt_rectangular(std::ostream &os, StmtType type) {
	switch (type) {
	case StmtType::kHead:
		this->gen_header_stmt_rectangular(os);
		break;
	case StmtType::kBody:
		this->gen_body_stmt_rectangular(os);
		break;
	default:
		this->logger_->error("Unknown statement type");
	}
}

void ParamTilingCodegen::gen_stmt_algebraic(std::ostream &os, StmtType type) {
	switch (type) {
	case StmtType::kHead:
		this->gen_header_stmt_algebraic(os);
		break;
	case StmtType::kBody:
		this->gen_body_stmt_algebraic(os);
		break;
	default:
		this->logger_->error("Unknown statement type");
	}
}

void ParamTilingCodegen::gen_stmt_scheduled(std::ostream &os, StmtType type) {
	switch (type) {
	case StmtType::kHead:
		this->gen_header_stmt_scheduled(os);
		break;
	case StmtType::kBody:
		this->gen_body_stmt_scheduled(os);
		break;
	default:
		this->logger_->error("Unknown statement type");
	}
}

void ParamTilingCodegen::gen_header_stmt_rectangular(std::ostream &os) {
	os << this->name_helper_.outer_for_ub_name() << " = ceild((" << this->data_.inner_for_ub_expr << ")";
	if (this->data_.inner_for_lb_expr.length() > 0) {
		os << " - (" << this->data_.inner_for_lb_expr << ")";
	}
	// CLooG bounds are inclusive: a singleton interval contains one point.
	os << " + 1, " << this->name_helper_.div_name() << ") - 1";
}

void ParamTilingCodegen::gen_header_stmt_algebraic(std::ostream &os) {
	isl_size npar = isl_set_dim(this->inner_domain_, isl_dim_param);
	std::string param_list;
	for (isl_size i = 0; i < npar; i += 1) {
		if (i != 0)
			param_list += ", ";
		param_list += isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
	}

	std::string non_empty, bound_args;
	for (std::size_t i = 0; i < this->tiling_depth_; i += 1) {
		TilingData *data = this->find_tiling_data_at_depth(i);
		assert(data != nullptr);
		bound_args += ", " + data->name_helper->inner_for_lb_name();
		bound_args += ", " + data->name_helper->inner_for_ub_name();
		if (!non_empty.empty())
			non_empty += " && ";
		non_empty += data->name_helper->inner_for_lb_name() + " <= " + data->name_helper->inner_for_ub_name();
	}

	// Slicing an enclosing level can leave an empty slice near the tip of a
	// triangular domain, with lb > ub. The count is meaningless there and Trahrhe
	// finds no matching branch. The guard is an expression, not a block: a header
	// statement is inserted text, and a closing brace would land in another
	// statement at another level of the tree.
	std::string ok = non_empty.empty() ? std::string("1") : ("(" + non_empty + ")");

	os << this->name_helper_.outer_for_ub_name() << " = " << ok << " ? " << this->name_helper_.div_name()
	   << " - 1 : -1;" << this->endline_;
	os << this->name_helper_.pc_max_name() << " = " << ok << " ? " << this->trahrhe_name_helper_.ehrhart_fn_name()
	   << "(" << param_list << bound_args << ") : 0;" << this->endline_;
	os << this->name_helper_.target_vol_name() << " = ";
	if (this->bound_compute_method_ == BoundComputeMethod::kFillFirst) {
		os << "ceild(" << this->name_helper_.pc_max_name() << ", " << this->name_helper_.div_name() << ")";
	}
	if (this->bound_compute_method_ == BoundComputeMethod::kFillLast) {
		os << this->name_helper_.pc_max_name() << " / " << this->name_helper_.div_name();
	}
	if (this->volume_check_strategy_ != VolumeCheckStrategy::kNoCheck) {
		os << ";" << this->endline_;
		// The threshold comes from volumeCheck.threshold (default: one tile volume of the next level).
		// Skip on an empty enclosing slice: pcmax is 0 there, so the check would
		// fire, and the dynamic strategies would reset ub to >= 0 and re-enable a
		// loop the guard above disabled (Trahrhe then gets lb > ub).
		os << "if(";
		if (!non_empty.empty()) {
			os << ok << " && ";
		}
		os << this->name_helper_.target_vol_name() << " <= " << this->volume_check_threshold_ << ") {"
		   << this->endline_;

		if (this->volume_check_strategy_ == VolumeCheckStrategy::kCheckAndWarn ||
			this->volume_check_strategy_ == VolumeCheckStrategy::kCheckAndDie) {
			os << "\tfprintf(stderr, \"Warning: computed volume is too small (" << this->name_helper_.target_vol_name()
			   << " <= " << this->volume_check_threshold_
			   << ").\\nTry with smaller divider or bigger parameters to increase tile "
				  "volume.\\n\");"
			   << this->endline_;
			if (this->volume_check_strategy_ == VolumeCheckStrategy::kCheckAndDie) {
				os << "\texit(1);" << this->endline_;
			}
		} else if (this->volume_check_strategy_ == VolumeCheckStrategy::kNoTileUntilThreshold) {
			os << "\t" << this->name_helper_.target_vol_name() << " = " << this->name_helper_.pc_max_name() << ";"
			   << this->endline_;
			os << "\t" << this->name_helper_.outer_for_ub_name() << " = 0;" << this->endline_;
		} else if (this->volume_check_strategy_ == VolumeCheckStrategy::kDynamicTileUntilThreshold) {
			std::string dyn_divider_name = "dynamicDivider";
			std::string min_divider_name = "minDivider";
			os << "\tunsigned long " << dyn_divider_name << " = 1;" << this->endline_;
			os << "\tunsigned long " << min_divider_name << " = max(1, floord(" << this->name_helper_.pc_max_name()
			   << ", " << this->volume_check_threshold_ << "));" << this->endline_;
			os << "\tif(" << min_divider_name << " < " << this->name_helper_.div_name() << ") {" << this->endline_;
			os << "\t\t" << dyn_divider_name << " = " << min_divider_name << ";" << this->endline_;
			os << "\t} else {" << this->endline_;
			os << "\t\t" << dyn_divider_name << " = floord(" << min_divider_name << ", "
			   << this->name_helper_.div_name() << ") * " << this->name_helper_.div_name() << ";" << this->endline_;
			os << "\t}" << this->endline_;
			os << "\t" << this->name_helper_.target_vol_name() << " = " << this->name_helper_.pc_max_name() << " / "
			   << dyn_divider_name << ";" << this->endline_;
			os << "\t" << this->name_helper_.outer_for_ub_name() << " = " << dyn_divider_name << " - 1;"
			   << this->endline_;
		}
		os << "}";
	}
}

void ParamTilingCodegen::gen_body_stmt_rectangular(std::ostream &os) {
	os << this->name_helper_.inner_for_lb_name() << " = " << this->name_helper_.div_name() << " * "
	   << this->outer_for_.iterator;
	os << "+(" << this->data_.inner_for_lb_expr << ");" << this->endline_;

	os << this->name_helper_.inner_for_ub_name() << " = min(" << this->name_helper_.div_name() << " * "
	   << this->outer_for_.iterator << " + " << this->name_helper_.div_name() << " - 1";
	os << "+(" << this->data_.inner_for_lb_expr << ")";
	os << ", (" << this->data_.inner_for_ub_expr << "));" << this->endline_;
	os << "if(" << this->data_.outer_for->iterator << " == " << this->name_helper_.outer_for_ub_name() << ") {"
	   << this->endline_;
	os << "\t" << this->name_helper_.inner_for_ub_name() << " = (" << this->data_.inner_for_ub_expr << ");"
	   << this->endline_;
	os << "}";
}

void ParamTilingCodegen::gen_body_stmt_algebraic(std::ostream &os) {
	isl_size npar = isl_set_dim(this->inner_domain_, isl_dim_param);

	// inner for lower bound
	os << this->name_helper_.inner_for_lb_name() << " = ";
	os << this->trahrhe_name_helper_.trahrhe_fn_name() << "(max(1, (" << this->outer_for_.iterator << ") * "
	   << this->name_helper_.target_vol_name() << ")";
	for (isl_size i = 0; i < npar; i += 1) {
		os << ", " << isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
	}

	for (size_t i = 0; i < this->tiling_depth_; i += 1) {
		TilingData *data = this->find_tiling_data_at_depth(i);
		assert(data != nullptr);
		os << ", " << data->name_helper->inner_for_lb_name();
		os << ", " << data->name_helper->inner_for_ub_name();
	}
	os << ")";
	if (this->bound_compute_method_ == BoundComputeMethod::kFillFirst) {
		os << " + !!" << this->outer_for_.iterator;
	}
	os << ";" << this->endline_;
	// inner for upper bound
	os << this->name_helper_.inner_for_ub_name() << " = ";
	os << this->trahrhe_name_helper_.trahrhe_fn_name() << "(min(" << this->name_helper_.pc_max_name() << ", ("
	   << this->outer_for_.iterator << " + 1) * " << this->name_helper_.target_vol_name() << ")";
	for (isl_size i = 0; i < npar; i += 1) {
		os << ", " << isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
	}
	for (std::size_t i = 0; i < this->tiling_depth_; i += 1) {
		TilingData *data = this->find_tiling_data_at_depth(i);
		assert(data != nullptr);
		os << ", " << data->name_helper->inner_for_lb_name();
		os << ", " << data->name_helper->inner_for_ub_name();
	}
	os << ")";
	if (this->bound_compute_method_ == BoundComputeMethod::kFillLast) {
		os << " - 1";
	}
	// last bound adjustment
	if (this->bound_compute_method_ == BoundComputeMethod::kFillLast) {
		os << ";" << this->endline_;
		os << "if(" << this->outer_for_.iterator << " == " << this->name_helper_.outer_for_ub_name() << ") {"
		   << this->endline_;
		os << "\t" << this->name_helper_.inner_for_ub_name() << " = (" << this->data_.inner_for_ub_expr << ");"
		   << this->endline_;
		os << "}";
	}

	if (this->bound_correction_strategy_ != BoundCorrectionStrategy::kNoCorrection) {
		os << ";" << this->endline_;
		// An empty slice (lb == ub + 1) is legitimate: a slice thinner than one
		// column has both ends on the same column. Trahrhe is non-decreasing, so
		// slice t+1 still starts at ub_t + 1 and the partition stays exact. Only
		// lb > ub + 1 (a gap) means the bounds are wrong.
		os << "if(" << this->name_helper_.inner_for_lb_name() << " > " << this->name_helper_.inner_for_ub_name()
		   << " + 1) {" << this->endline_;
		if (this->bound_correction_strategy_ == BoundCorrectionStrategy::kShoutAndContinue ||
			this->bound_correction_strategy_ == BoundCorrectionStrategy::kShoutAndDie) {
			os << "\tfprintf(stderr, \"Error: computed bounds are incorrects ("
			   << this->name_helper_.inner_for_lb_name() << " > " << this->name_helper_.inner_for_ub_name()
			   << " + 1).\\nTry with smaller divider or bigger parameters to increase tile volume.\\n\");"
			   << this->endline_;
			if (this->bound_correction_strategy_ == BoundCorrectionStrategy::kShoutAndDie) {
				os << "\texit(1);" << this->endline_;
			}
		} else if (this->bound_correction_strategy_ == BoundCorrectionStrategy::kCorrect) {
			os << "\t" << this->name_helper_.inner_for_ub_name() << " = " << this->name_helper_.inner_for_lb_name()
			   << ";" << this->endline_;
		}
		os << "}";
	}
}

void ParamTilingCodegen::set_endline(std::string endline) {
	this->endline_ = endline;
}

void ParamTilingCodegen::set_volume_check_threshold(std::string threshold) {
	if (threshold.empty()) {
		this->logger_->warn("Volume check threshold is empty. Default to {}", this->volume_check_threshold_.c_str());
		return;
	}
	this->volume_check_threshold_ = threshold;
}

void ParamTilingCodegen::gen_header_stmt_scheduled(std::ostream &os) {
	isl_size npar = isl_set_dim(this->inner_domain_, isl_dim_param);

	if (this->tiling_depth_ == 0) {
		std::string tile_array_name = this->trahrhe_name_helper_.tile_array_name();
		std::string schedule_name = this->trahrhe_name_helper_.schedule_name();
		os << "SCHEDULE_ALLOC(" << tile_array_name << ", " << schedule_name << ");" << this->endline_;
		os << "SCHEDULE_COMPUTE(" << this->trahrhe_name_helper_.get_prefix() << ", " << tile_array_name << ", "
		   << schedule_name;
		for (isl_size i = 0; i < npar; i += 1) {
			os << ", " << isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
		}
		os << ");" << this->endline_;

		os << this->name_helper_.outer_for_ub_name() << " = " << schedule_name << ".len - 1;" << this->endline_;
	}
	if (this->tiling_depth_ == 1) {
		TilingData *data = this->find_tiling_data_at_depth(0);
		assert(data != nullptr);
		std::string tile_array_name = data->trahrhe_name_helper->tile_array_name();
		std::string schedule_name = data->trahrhe_name_helper->schedule_name();
		os << this->name_helper_.outer_for_ub_name() << " = " << schedule_name << ".fronts["
		   << data->outer_for->iterator << "].len - 1;" << this->endline_;
	}
}

void ParamTilingCodegen::gen_body_stmt_scheduled(std::ostream &os) {
	if (this->tiling_depth_ == 0) {
		return;
	}
	if (this->tiling_depth_ > 1) {
		this->logger_->warn("Scheduled tiling depth is > 1. This is really weird...");
		return;
	}

	TilingData *outer_data = this->find_tiling_data_at_depth(0);
	assert(outer_data != nullptr);
	std::string tile_array_name = outer_data->trahrhe_name_helper->tile_array_name();
	std::string schedule_name = outer_data->trahrhe_name_helper->schedule_name();

	std::string schedule_access_name =
		schedule_name + ".fronts[" + outer_data->outer_for->iterator + "].tiles[" + this->outer_for_.iterator + "]";

	os << outer_data->name_helper->inner_for_lb_name() << " = " << schedule_access_name << "->lb0;" << this->endline_;
	os << outer_data->name_helper->inner_for_ub_name() << " = " << schedule_access_name << "->ub0;" << this->endline_;
	os << this->name_helper_.inner_for_lb_name() << " = " << schedule_access_name << "->lb1;" << this->endline_;
	os << this->name_helper_.inner_for_ub_name() << " = " << schedule_access_name << "->ub1;" << this->endline_;
}

void ParamTilingCodegen::gen_schedule_header_file(std::ostream &os) {
	// sanity check
	// The statements already call SCHEDULE_ALLOC/SCHEDULE_COMPUTE: returning
	// without a header would emit code that does not compile, so fail instead.
	auto unsupported = [&](const std::string &why) {
		std::string msg = "Parameter tiling: scheduled tiling (used for skewed tiles) is not supported here: " + why;
		this->logger_->error(msg);
		throw std::runtime_error(msg);
	};
	if (this->tiling_depth_ != 0) {
		unsupported("the scheduled levels must be the two outermost tiled loops");
	}
	if (this->group_.tiling_data.size() < 2) {
		unsupported("a statement group has a single tiled loop, two are needed");
	}
	if (this->tiling_type_ != ParamTilingType::kScheduled) {
		unsupported("the tiling type of the outermost level is not 'scheduled'");
	}
	// done sanity check
	// generate the header file

	std::string header_macro = "PESTO_RUNTIME_SCHEDULE_" + this->trahrhe_name_helper_.get_prefix() + "_H";
	std::string var_type = "long int";
	isl_size npar = isl_set_dim(this->inner_domain_, isl_dim_param);

	TilingData &t1_data = *this->group_.tiling_data[1];
	// multi include guard
	os << "#ifndef " << header_macro << std::endl;
	os << "#define " << header_macro << std::endl;

	// copy template schedule.h
	os << kScheduleTemplate << std::endl;

	// init tiles function
	os << "PESTO_RUNTIME_INIT_TILE_PROTO(" << this->trahrhe_name_helper_.get_prefix();
	for (isl_size i = 0; i < npar; i += 1) {
		os << ", " << var_type << " " << isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
	}
	os << ") {" << this->endline_;

	// name helper is not required here, we are declaring local scope variables
	// but required for the trahrhe functions calls
	indent_tabs(os, 1);
	os << var_type << " " << this->name_helper_.pc_max_name() << " = " << this->trahrhe_name_helper_.ehrhart_fn_name()
	   << "(";
	for (isl_size i = 0; i < npar; i += 1) {
		if (i != 0) {
			os << ", ";
		}
		os << isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
	}
	os << ");" << this->endline_;

	indent_tabs(os, 1);
	os << var_type << " " << this->name_helper_.target_vol_name() << " = " << this->name_helper_.pc_max_name() << " / "
	   << this->name_helper_.div_name() << ";" << this->endline_;

	indent_tabs(os, 1);
	os << var_type << " " << t1_data.name_helper->pc_max_name() << ", " << t1_data.name_helper->target_vol_name() << ";"
	   << this->endline_;

	indent_tabs(os, 1);

	indent_tabs(os, 1);
	os << var_type << " " << this->name_helper_.inner_for_lb_name() << ", " << this->name_helper_.inner_for_ub_name()
	   << ";" << this->endline_;

	os << "#pragma omp parallel for firstprivate(" << this->name_helper_.pc_max_name() << ", "
	   << this->name_helper_.target_vol_name() << ") " //
	   << "private(" << t1_data.name_helper->pc_max_name() << ", " << t1_data.name_helper->target_vol_name() << ", "
	   << this->name_helper_.inner_for_lb_name() << ", " << this->name_helper_.inner_for_ub_name() << ")"
	   << this->endline_;
	indent_tabs(os, 1);
	os << "for(" << var_type << " __pesto_t0 = 0; __pesto_t0 < " << this->name_helper_.div_name() << "; ++__pesto_t0) {"
	   << this->endline_;
	indent_tabs(os, 2);
	os << var_type << " " << this->name_helper_.inner_for_lb_name() << " = "
	   << this->trahrhe_name_helper_.trahrhe_fn_name() << "(max(1, __pesto_t0 * "
	   << this->name_helper_.target_vol_name() << ")";
	for (isl_size i = 0; i < npar; i += 1) {
		os << ", " << isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
	}
	os << ");" << this->endline_;

	indent_tabs(os, 2);
	os << var_type << " " << this->name_helper_.inner_for_ub_name() << " = "
	   << this->trahrhe_name_helper_.trahrhe_fn_name() << "(min(" << this->name_helper_.pc_max_name()
	   << ", (__pesto_t0 + 1) * " << this->name_helper_.target_vol_name() << ")";
	for (isl_size i = 0; i < npar; i += 1) {
		os << ", " << isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
	}
	os << ") - 1;" << this->endline_;

	indent_tabs(os, 2);
	os << "if(__pesto_t0 == " << this->name_helper_.div_name() << " - 1) {" << this->endline_;
	indent_tabs(os, 3);
	os << "\t" << this->name_helper_.inner_for_ub_name() << " = (" << this->data_.inner_for_ub_expr << ");"
	   << this->endline_;
	indent_tabs(os, 2);
	os << "}" << this->endline_;

	indent_tabs(os, 2);
	os << t1_data.name_helper->pc_max_name() << " = " << t1_data.trahrhe_name_helper->ehrhart_fn_name() << "(";
	for (isl_size i = 0; i < npar; i += 1) {
		if (i != 0) {
			os << ", ";
		}
		os << isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
	}
	os << ", " << this->name_helper_.inner_for_lb_name() << ", " << this->name_helper_.inner_for_ub_name() << ");"
	   << this->endline_;

	indent_tabs(os, 2);
	os << t1_data.name_helper->target_vol_name() << " = " << t1_data.name_helper->pc_max_name() << " / "
	   << t1_data.name_helper->div_name() << ";" << this->endline_;

	indent_tabs(os, 2);
	os << "for(" << var_type << " __pesto_t1 = 0; __pesto_t1 < " << t1_data.name_helper->div_name()
	   << "; ++__pesto_t1) {" << this->endline_;

	indent_tabs(os, 3);
	os << "tileArray[__pesto_t0][__pesto_t1].t0 = __pesto_t0;" << this->endline_;
	indent_tabs(os, 3);
	os << "tileArray[__pesto_t0][__pesto_t1].t1 = __pesto_t1;" << this->endline_;
	indent_tabs(os, 3);
	os << "tileArray[__pesto_t0][__pesto_t1].lb0 = " << this->name_helper_.inner_for_lb_name() << ";" << this->endline_;
	indent_tabs(os, 3);
	os << "tileArray[__pesto_t0][__pesto_t1].ub0 = " << this->name_helper_.inner_for_ub_name() << ";" << this->endline_;
	indent_tabs(os, 3);
	os << "tileArray[__pesto_t0][__pesto_t1].lb1 = " << t1_data.trahrhe_name_helper->trahrhe_fn_name()
	   << "(max(1, __pesto_t1 * " << t1_data.name_helper->target_vol_name() << ")";
	for (isl_size i = 0; i < npar; i += 1) {
		os << ", " << isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
	}
	os << ", " << this->name_helper_.inner_for_lb_name() << ", " << this->name_helper_.inner_for_ub_name() << ");"
	   << this->endline_;
	indent_tabs(os, 3);
	os << "tileArray[__pesto_t0][__pesto_t1].ub1 = " << t1_data.trahrhe_name_helper->trahrhe_fn_name() << "(min("
	   << t1_data.name_helper->pc_max_name() << ", (__pesto_t1 + 1) * " << t1_data.name_helper->target_vol_name()
	   << ")";
	for (isl_size i = 0; i < npar; i += 1) {
		os << ", " << isl_set_get_dim_name(this->inner_domain_, isl_dim_param, i);
	}
	os << ", " << this->name_helper_.inner_for_lb_name() << ", " << this->name_helper_.inner_for_ub_name() << ") - 1;"
	   << this->endline_;
	indent_tabs(os, 3);
	os << "tileArray[__pesto_t0][__pesto_t1].marked = 0;" << this->endline_;
	indent_tabs(os, 3);
	os << "if(__pesto_t1 == " << t1_data.name_helper->div_name() << " - 1) {" << this->endline_;
	indent_tabs(os, 4);
	os << "tileArray[__pesto_t0][__pesto_t1].ub1 = " << (*this->group_.tiling_data[1]).inner_for_ub_expr << ";"
	   << this->endline_;
	indent_tabs(os, 3);
	os << "}" << this->endline_;

	indent_tabs(os, 2);
	os << "}" << this->endline_;

	indent_tabs(os, 1);
	os << "}" << this->endline_;

	os << "}" << this->endline_;

	os << "#endif // " << header_macro << this->endline_;
}

using pesto::ptile::NameHelper;

NameHelper::NameHelper(int depth, std::string outer_for_it, std::string inner_for_it)
	: depth_(depth)
	, sep_("_")
	, prefix_("")
	, outer_for_it_(outer_for_it)
	, inner_for_it_(inner_for_it) //
{}

NameHelper::~NameHelper() {}

std::string &NameHelper::get_separator() {
	return this->sep_;
}
std::string &NameHelper::get_prefix() {
	return this->prefix_;
}
std::string NameHelper::get_prefix_str() {
	return (this->prefix_ != "" ? this->prefix_ + this->sep_ : "");
}

void NameHelper::set_separator(std::string sep) {
	this->sep_ = sep;
}
void NameHelper::set_prefix(std::string prefix) {
	this->prefix_ = prefix;
}

std::string NameHelper::outer_for_lb_name() {
	return this->get_prefix_str() + "lb" + this->outer_for_it_;
}
std::string NameHelper::outer_for_ub_name() {
	return this->get_prefix_str() + "ub" + this->outer_for_it_;
}
std::string NameHelper::inner_for_lb_name() {
	return this->get_prefix_str() + "lb" + this->inner_for_it_;
}
std::string NameHelper::inner_for_ub_name() {
	return this->get_prefix_str() + "ub" + this->inner_for_it_;
}
std::string NameHelper::div_name() {
	return "DIV" + std::to_string(this->depth_);
}
std::string NameHelper::target_vol_name() {
	return this->get_prefix_str() + "TARGET" + this->sep_ + "VOL" + this->sep_ + "L" + std::to_string(this->depth_);
}
std::string NameHelper::pc_max_name() {
	return this->trahrhe_iterator_name() + this->sep_ + "pcmax";
}
std::string NameHelper::ehrhart_fn_name() {
	std::string it_name = this->trahrhe_iterator_name();
	return it_name + this->sep_ + "Ehrhart";
}

std::string NameHelper::ehrhart_max_fn_name() {
	return this->trahrhe_iterator_name() + this->sep_ + "Ehrhart" + this->sep_ + "max";
}

std::string NameHelper::trahrhe_fn_name() {
	std::string it_name = this->trahrhe_iterator_name();
	return it_name + this->sep_ + "trahrhe" + this->sep_ + it_name;
}
std::string NameHelper::trahrhe_iterator_name() {
	return this->get_prefix_str() + this->inner_for_it_;
}

std::string NameHelper::schedule_name() {
	return this->get_prefix_str() + "schedule";
}
std::string NameHelper::tile_array_name() {
	return this->get_prefix_str() + "tiles";
}

std::string NameHelper::inner_for_iterator_name() {
	return this->inner_for_it_;
}
