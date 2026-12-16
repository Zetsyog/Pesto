/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <cloog/isl/cloog.h>

#include <osl/osl.h>

#include <isl/aff.h>
#include <isl/constraint.h>
#include <isl/ctx.h>
#include <isl/local_space.h>
#include <isl/options.h>
#include <isl/val.h>

#include <trahrhe/trahrhe.h>

#include <pesto/byproduct/HeaderFile.hpp>
#include <pesto/ir/ClastIR.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/metadata/FileInfo.hpp>
#include <pesto/metadata/Macro.hpp>
#include <pesto/metadata/VarDecl.hpp>
#include <pesto/pass/CloogCodegenPass.hpp>
#include <pesto/pass/ParamTilingPass.hpp>
#include <pesto/pass/Pass.hpp>
#include <pesto/pass/PlutoPass.hpp>
#include <pesto/support/clast.h>
#include <pesto/support/isl.h>
#include <pesto/support/osl.h>

#include "ptile/ParamTilingCodegen.hpp"
#include "ptile/StmtGroup.hpp"

using pesto::Bundle;
using pesto::pass::ParamTilingPass;
using pesto::ptile::StmtGroup;
using pesto::ptile::TilingData;

namespace {

/* Trahrhe emits the polynomials of EVERY dimension of the domain it is given,
 * including dimensions BORROWED from another group — which another header
 * already defines. Guard each function by name: the first header to define it
 * wins, later ones become no-ops. */
std::string guard_trahrhe_header(const std::string &src) {
	static const std::string kSig = "static inline long int ";

	size_t first = src.find(kSig);
	if (first == std::string::npos) {
		return src;
	}

	std::string out = src.substr(0, first); /* prologue: #include, macros */

	for (size_t pos = first; pos != std::string::npos;) {
		size_t next = src.find(kSig, pos + kSig.size());
		size_t end = (next == std::string::npos) ? src.size() : next;

		size_t name_start = pos + kSig.size();
		size_t paren = src.find('(', name_start);
		std::string name = (paren == std::string::npos) ? "" : src.substr(name_start, paren - name_start);

		if (name.empty()) {
			out.append(src, pos, end - pos);
		} else {
			out += "#ifndef PESTO_TRAHRHE_FN_" + name + "\n";
			out += "#define PESTO_TRAHRHE_FN_" + name + "\n";
			out.append(src, pos, end - pos);
			out += "#endif /* PESTO_TRAHRHE_FN_" + name + " */\n\n";
		}

		pos = next;
	}
	return out;
}

/* Name of the first variable of `names` that `expr` uses, or nullptr. */
const char *clast_expr_used_name(const struct clast_expr *expr, const std::set<std::string> &names) {
	if (expr == nullptr) {
		return nullptr;
	}
	switch (expr->type) {
	case clast_expr_name: {
		const auto *name = (const struct clast_name *)expr;
		return names.count(name->name) != 0 ? name->name : nullptr;
	}
	case clast_expr_term:
		return clast_expr_used_name(((const struct clast_term *)expr)->var, names);
	case clast_expr_bin:
		return clast_expr_used_name(((const struct clast_binary *)expr)->LHS, names);
	case clast_expr_red: {
		const auto *red = (const struct clast_reduction *)expr;
		for (int i = 0; i < red->n; i += 1) {
			if (const char *found = clast_expr_used_name(red->elts[i], names)) {
				return found;
			}
		}
		return nullptr;
	}
	}
	return nullptr;
}

/* Projects `set` (borrowed) onto its first `n` dimensions. */
__isl_give isl_set *isl_set_prefix(__isl_keep isl_set *set, isl_size n) {
	isl_set *res = isl_set_copy(set);
	isl_size ndim = isl_set_dim(res, isl_dim_set);
	return isl_set_project_out(res, isl_dim_set, n, ndim - n);
}

} // namespace

namespace pesto::pass {
namespace {

/** The state of one ParamTilingPass::apply call. */
class ParamTilingRun {
  public:
	ParamTilingRun(const ParamTilingPass::Options &options, std::shared_ptr<spdlog::logger> logger);
	~ParamTilingRun();
	ParamTilingRun(const ParamTilingRun &) = delete;
	ParamTilingRun &operator=(const ParamTilingRun &) = delete;

	Bundle apply(Bundle &&bundle);

  private:
	using TilingType = ParamTilingPass::TilingType;
	using SkewedTilesPolicy = ParamTilingPass::SkewedTilesPolicy;
	using VolumeCheckTrigger = ParamTilingPass::VolumeCheckTrigger;
	using BoundComputeMethod = ParamTilingPass::BoundComputeMethod;
	using BoundCorrectionStrategy = ParamTilingPass::BoundCorrectionStrategy;
	using VolumeCheckStrategy = ParamTilingPass::VolumeCheckStrategy;
	using Options = ParamTilingPass::Options;

	const Options &options_;
	std::shared_ptr<spdlog::logger> logger_;

	/* polyhedral stuff */
	isl_ctx *ctx_;		   /* isl context */
	isl_printer *printer_; /* isl printer, used to print isl objects to string */

	/* the tiling types of the current run: the options', or the scheduled fallback */
	std::vector<TilingType> tiling_types_;
	TilingType get_tiling_type(std::size_t depth);
	void push_tiling_type(TilingType type);
	void clear_tiling_types();

	/* stmt utilities */
	int inserted_stmts_ = 0;

	/* str utilities */
	std::vector<std::shared_ptr<std::string>> names_; /* those string should survive till the end of pesto */

	std::vector<std::pair<int, std::string>> trahrhe_domain_list_; /* trahrhe domains */

	/**
	 * Tiling dimensions already claimed, keyed by their tile loop.
	 * Non-owning: the ptile::TilingData lives in the owning group's vector.
	 * Several groups can share one tile loop (Pluto emits a single t4 loop
	 * enclosing both the init loop and the compute nest); they must share
	 * ONE partition, otherwise the OpenMP loop bound and the tile bounds
	 * come from different Ehrhart polynomials.
	 */
	std::map<struct clast_for *, ptile::TilingData *> shared_tiling_data_;

	/* code gen */
	std::vector<std::pair<int, std::string>> statements_; /* list of statements id and their content */
	std::vector<std::string> var_list_;
	/* Runtime schedule header (scheduled tiling): the init functions of every group, written once next to
	 * the output file. */
	std::string schedule_header_;

	bool are_tile_skewed(osl_scop_p &scop);
	std::optional<std::pair<int, int>> get_skewed_tiling_dimensions(osl_statement_p stmt);

	void undo_tile_skewing(osl_scop_p &scop);

	/* param tiling methods */
	std::vector<std::unique_ptr<ptile::StmtGroup>> compute_stmt_groups(CloogProgram *cloog_program,
																	   struct clast_root *root);

	void tile_group(CloogProgram *cloog_program, CloogOptions *cloog_options, struct clast_root *root,
					ptile::StmtGroup &group);

	void associate_tiling_for(struct clast_root *root, ptile::StmtGroup &group);

	void insert_statements(CloogOptions *cloog_options, struct clast_root *root, ptile::TilingData &data);

	void replace_inner_for_bounds(CloogProgram *cloog_program, ptile::StmtGroup &group, ptile::TilingData &data);

	void replace_outer_for_bounds(ptile::StmtGroup &group, ptile::TilingData &data);

	void generate_statements(ptile::StmtGroup &group);

	__isl_give isl_set *drop_tiling_constraints(__isl_take isl_set *set, ptile::StmtGroup &group);

	__isl_give isl_set *move_non_tiled_dimensions_to_parameters(__isl_take isl_set *set, ptile::StmtGroup &group);

	void declare_variable(std::string var_name);

	void declare_group_variables(ptile::StmtGroup &group);

	void compute_trahrhe_domain(ptile::StmtGroup &group);

	void update_omp_pragma(ptile::StmtGroup &group);

	__isl_give isl_set *remove_tiling_dimensions(ptile::StmtGroup &group, __isl_take isl_set *domain);

	pesto::ptile::ParamTilingCodegen get_codegen(ptile::StmtGroup &group, ptile::TilingData &data);

	void compute_tiling_data_bound_expr(CloogProgram *cloog_program, ptile::StmtGroup &group, ptile::TilingData &data);

	int compute_data_tiling_depth(struct clast_root *root, ptile::StmtGroup &group, ptile::TilingData &data);

	void compute_untiled_domain(CloogProgram *cloog_program, ptile::StmtGroup &group);

	/**
	 * Throws when the tile bounds of `group` would not cover every statement of
	 * the group. The tile volumes and bounds are computed on the domain of the
	 * innermost loop around the group's deepest statement: a statement of the
	 * group with a larger domain on the tiled dimensions would lose its first
	 * iterations.
	 */
	void check_group_coverage(struct clast_root *root, ptile::StmtGroup &group);

	/**
	 * Throws when an expression the pass does not rewrite (a guard, the bounds of
	 * an untiled loop, an assignment) still uses the iterator of a
	 * tile loop that the pass replaces: the iterator then counts parametric
	 * tiles, and the expression no longer means what CLooG generated it for.
	 */
	void check_stale_tile_references(struct clast_root *root);
};

} // namespace
} // namespace pesto::pass

using pesto::pass::ParamTilingRun;

pesto::pass::ParamTilingPass::ParamTilingPass() : ParamTilingPass(Options()) {}

pesto::pass::ParamTilingPass::ParamTilingPass(Options options) : IPass("param-tiling"), options_(std::move(options)) {}

pesto::pass::ParamTilingPass::~ParamTilingPass() = default;

Bundle pesto::pass::ParamTilingPass::apply(Bundle &&bundle) {
	return ParamTilingRun(options_, logger_).apply(std::move(bundle));
}

pesto::pass::ParamTilingRun::ParamTilingRun(const Options &options, std::shared_ptr<spdlog::logger> logger)
	: options_(options), logger_(std::move(logger)), ctx_(isl_ctx_alloc()), printer_(isl_printer_to_str(ctx_)) {}

pesto::pass::ParamTilingRun::~ParamTilingRun() {
	isl_printer_free(this->printer_);
	isl_ctx_free(this->ctx_);
}

std::set<std::string> pesto::pass::ParamTilingPass::input_ir() const {
	return {pesto::ir::OpenScopIR::get_id()};
}

std::string pesto::pass::ParamTilingPass::output_ir() const {
	return pesto::ir::ClastIR::get_id();
}

Bundle pesto::pass::ParamTilingRun::apply(Bundle &&bundle) {
	auto *scop_ir = dynamic_cast<pesto::ir::OpenScopIR *>(bundle.get_ir());
	osl_scop_p scop = scop_ir->c_scop();

	std::filesystem::path output_file("anonymous.c");
	if (bundle.metadata.has<pesto::metadata::FileInfo>()) {
		auto &file_info = bundle.metadata.get<pesto::metadata::FileInfo>();
		output_file = file_info.output;
	}

	// The run works on a copy: the scheduled fallback below must not change the options.
	this->tiling_types_ = options_.tiling_types;

	if (this->are_tile_skewed(scop)) {
		// With skewed tile loops the tiles of a level depend on each other, and only
		// run-time scheduling of the two outer levels keeps the parallel tile loop
		// legal. That scheduled tiling is an abandoned experiment (barely tested, no
		// speedup measured): it must be asked for explicitly.
		if (options_.skewed_tiles_policy == SkewedTilesPolicy::kError) {
			std::string msg =
				"Parameter tiling: the tile loops are skewed. param-tiling only supports this with the "
				"experimental run-time scheduled tiling, which is disabled by default. Use isl-tpz-tiling "
				"for this kernel, or set \"skewed-tiles\": \"scheduled\" to force it.";
			this->logger_->error(msg);
			throw std::runtime_error(msg);
		}
		logger_->warn("Detected skewing over tiling loops. Switching to run-time scheduled tiling: this is "
					  "EXPERIMENTAL, barely tested, and not expected to be faster. Prefer isl-tpz-tiling.");

		this->clear_tiling_types();
		this->push_tiling_type(TilingType::kScheduled);
		this->push_tiling_type(TilingType::kScheduled);
		this->push_tiling_type(TilingType::kRectangular);

		// Undo tile skewing ?
		this->undo_tile_skewing(scop);
	}

	// generate the clast
	logger_->info("Generating clast");

	bundle = GenClastPass(options_.gen_clast).apply(std::move(bundle));
	if (bundle.empty()) {
		logger_->error("Clast generation failed");
		throw std::runtime_error("Clast generation failed");
	}
	if (bundle.get_ir()->id() != pesto::ir::ClastIR::get_id()) {
		logger_->error("Expected ClastIR after GenClastPass, got {}", bundle.get_ir()->id().c_str());
		throw std::runtime_error("Unexpected IR after GenClastPass");
	}

	auto *clast_ir = dynamic_cast<pesto::ir::ClastIR *>(bundle.get_ir());

	CloogProgram *cloog_program = clast_ir->get_cloog_program();
	CloogOptions *cloog_options = clast_ir->get_cloog_options();
	struct clast_root *root = (struct clast_root *)clast_ir->get();

	this->names_.clear();
	this->statements_.clear();
	this->var_list_.clear();
	this->schedule_header_.clear();
	this->inserted_stmts_ = 0;
	this->trahrhe_domain_list_.clear();

	if (root == nullptr) {
		logger_->error("Clast root is null");
		throw std::runtime_error("Clast root is null");
	}

	// Then we must create group of statement that can be tiled together
	// i.e tiling bands
	this->logger_->info("Computing stmt groups...");
	auto stmt_groups = this->compute_stmt_groups(cloog_program, root);

	this->logger_->info("Found {} statements groups", stmt_groups.size());

	if (stmt_groups.size() == 0) {
		logger_->warn("No statement groups found, skipping tiling");
		return std::move(bundle);
	}

	for (auto &group : stmt_groups) {
		// First we need to associate for each tiled dimension its inner and outer
		// for
		this->associate_tiling_for(root, *group);

		// compute the domain of each group without the tiling dimensions, this will be used for trahrhe
		this->compute_untiled_domain(cloog_program, *group);

		// compute tiling data bound expressions
		for (auto &data : group->tiling_data) {
			this->compute_tiling_data_bound_expr(cloog_program, *group, *data);
		}
	}

	// Both checks must run before the tile loops are rewritten. They reject the
	// scops for which the generated code would silently skip or repeat
	// iterations (NPDP zuker and counting_im), see issue #2.
	for (auto &group : stmt_groups) {
		this->check_group_coverage(root, *group);
	}
	this->check_stale_tile_references(root);

	// Scheduled tiling (chosen above for skewed tiles) schedules the two outermost
	// tiled loops of a group at run time: a group with fewer tiled levels cannot
	// get its schedule header. Fail now, before any code is generated, instead
	// of emitting calls to schedule functions that are never defined.
	if (this->get_tiling_type(0) == TilingType::kScheduled && this->get_tiling_type(1) == TilingType::kScheduled) {
		for (auto &group : stmt_groups) {
			bool has_depth0 = std::any_of(group->tiling_data.begin(), group->tiling_data.end(),
										  [](const std::unique_ptr<TilingData> &d) { return d->tiling_depth == 0; });
			if (has_depth0 && group->tiling_data.size() < 2) {
				std::string msg = "Parameter tiling: the tiles are skewed, which needs scheduled tiling over two tiled "
								  "loops, but statement group " +
								  std::to_string(group->id) +
								  " has a single tiled loop: parameter tiling does not support this scop.";
				this->logger_->error(msg);
				throw std::runtime_error(msg);
			}
		}
	}

	this->logger_->info("Applying tiling...");

	// then for each statement group we apply the tiling
	for (auto &group : stmt_groups) {
		this->tile_group(cloog_program, cloog_options, root, *group);
	}

	for (auto &name : this->names_) {
		clast_ir->names.push_back(name);
	}

	auto &macro_data = bundle.metadata.get<pesto::metadata::Macro>();
	for (auto &pair : this->statements_) {
		macro_data.define_func("S" + std::to_string(pair.first), "", pair.second);
	}

	auto &var_decl_data = bundle.metadata.get<pesto::metadata::VarDecl>();
	for (auto &var : this->var_list_) {
		var_decl_data.add_var(var);
	}

	// compute the maximum trahrhe tile level
	int max_trahrhe_tile_level = 0;
	for (auto &pair : this->trahrhe_domain_list_) {
		if (pair.first > max_trahrhe_tile_level) {
			max_trahrhe_tile_level = pair.first;
		}
	}
	for (int i = 0; i <= max_trahrhe_tile_level; i++) {
		macro_data.non_processed_list.push_back("#ifndef DIV" + std::to_string(i) +
												"\n"
												"#define DIV" +
												std::to_string(i) +
												" 8\n"
												"#endif");
	}

	if (options_.should_gen_trahrhe) {
		int domain_count = 0;

		std::filesystem::path output_dir = ".";
		std::string filename = "header.";
		if (!output_file.stem().string().empty()) {
			filename = output_file.stem().string() + ".";
		}
		if (output_file.has_parent_path()) {
			output_dir = output_file.parent_path();
		}

		for (auto &pair : this->trahrhe_domain_list_) {
			std::string header_filename = filename + "trahrhe." + std::to_string(domain_count) + ".h";

			trahrhe_context_t *trahrhe_ctx = trahrhe_context_alloc();
			trahrhe_context_use_dichotomy(trahrhe_ctx, options_.should_use_trahrhe_dichotomy);
			trahrhe_context_set_verbosity(trahrhe_ctx, TRAHRHE_VERBOSITY_INFO);
			trahrhe_context_parse_input_domain(trahrhe_ctx, (char *)pair.second.c_str());
			trahrhe_context_set_tile_level(trahrhe_ctx, pair.first);
			trahrhe_context_set_gen_header_level(trahrhe_ctx, -1);

			trahrhe_expr_list_t *trahrhe_expr_list = trahrhe_get_inverted_polynomials_expr(trahrhe_ctx);
			if (trahrhe_expr_list == NULL) {
				logger_->error("Could not compute trahrhe expr");
				trahrhe_context_free(trahrhe_ctx);
				continue;
			}

			std::string header_path = (output_dir / header_filename).string();
			logger_->debug("trahrhe header = {}", header_path.c_str());
			logger_->debug("trahrhe level  = {}", pair.first);
			logger_->debug("trahrhe domain = {}", pair.second.c_str());

			/* capture trahrhe's output in memory so we can guard it before writing */
			char *trahrhe_buf = nullptr;
			size_t trahrhe_buflen = 0;

			/* open a memory stream to capture trahrhe's output */
			FILE *fp = open_memstream(&trahrhe_buf, &trahrhe_buflen);
			if (fp == NULL) {
				/* on error just free the memory and continue */
				logger_->error("Error: Could not open memory stream for {}", header_filename.c_str());
				trahrhe_expr_list_free(trahrhe_expr_list);
				continue;
			}

			if (trahrhe_generate_header(trahrhe_ctx, fp, trahrhe_expr_list) != 0) {
				logger_->error("Error: Could not generate trahrhe header for {}", header_filename.c_str());
				fclose(fp);
				trahrhe_expr_list_free(trahrhe_expr_list);
				continue;
			}

			fclose(fp); /* flushes into trahrhe_buf */

			std::ofstream ofs(header_path);
			ofs << guard_trahrhe_header(std::string(trahrhe_buf, trahrhe_buflen));
			ofs.close();
			free(trahrhe_buf);

			logger_->info("Generated trahrhe header file: {}", header_filename.c_str());

			bundle.add_byproduct(std::make_unique<pesto::byproduct::HeaderFile>(header_path));

			// TODO: function to generate the header file name
			domain_count++;

			trahrhe_expr_list_free(trahrhe_expr_list);
			trahrhe_context_free(trahrhe_ctx);
		}
	}
	// Tile scheduling
	if (this->get_tiling_type(0) == TilingType::kScheduled && this->get_tiling_type(1) == TilingType::kScheduled) {
		std::filesystem::path output_dir = ".";
		std::string filename = "anonymous";
		if (!output_file.stem().string().empty()) {
			filename = output_file.stem().string();
		}
		if (output_file.has_parent_path()) {
			output_dir = output_file.parent_path();
		}
		std::string schedule_filename = filename + ".trahrhe.schedule.n" + std::to_string(0) + ".h";
		std::filesystem::path schedule_file = output_dir / schedule_filename;

		std::ofstream ofs(schedule_file);
		ofs << this->schedule_header_;
		ofs.close();
		if (!ofs) {
			throw std::runtime_error("Cannot write schedule header " + schedule_file.string());
		}

		bundle.add_byproduct(std::make_unique<byproduct::HeaderFile>(schedule_file.string()));

		logger_->info("Generated schedule file: {}", schedule_filename.c_str());
	}
	return std::move(bundle);
}

bool pesto::pass::ParamTilingRun::are_tile_skewed(osl_scop_p &scop) {
	for (osl_statement_p stmt = scop->statement; stmt != nullptr; stmt = stmt->next) {
		if (this->get_skewed_tiling_dimensions(stmt).has_value()) {
			return true;
		}
	}
	return false;
}

std::optional<std::pair<int, int>> pesto::pass::ParamTilingRun::get_skewed_tiling_dimensions(osl_statement_p stmt) {

	osl_relation_p domain = stmt->domain;
	osl_relation_p scat = stmt->scattering;

	std::vector<int> tiling_dims;
	int ndim = domain->nb_output_dims;

	for (int i = 0; i < ndim; i++) {
		// ignore equalities
		if (pesto_osl_relation_is_row_equality(domain, i)) {
			continue;
		}
		if (pesto_osl_relation_is_tiling_dim(domain, i)) {
			tiling_dims.push_back(i);
		}
	}

	int d1 = -1;
	for (int i = 0; i < scat->nb_rows; i++) {
		int involved_tiled_dims = 0;
		for (auto &dim : tiling_dims) {
			int dim_idx = 1 + scat->nb_output_dims + dim;
			if (!osl_int_zero(scat->precision, scat->m[i][dim_idx])) {
				involved_tiled_dims++;
			}
		}
		if (involved_tiled_dims == 2) {
			d1 = i;
			break;
		}
	}

	if (d1 == -1) {
		return std::nullopt;
	}

	for (int i = 0; i < scat->nb_rows; i++) {
		if (i == d1) {
			continue;
		}
		for (auto &dim : tiling_dims) {
			if (osl_int_eq(scat->precision, scat->m[d1][1 + scat->nb_input_dims + dim],
						   scat->m[i][1 + scat->nb_output_dims + dim])) {
				return std::make_pair(d1, i);
			}
		}
	}

	return std::nullopt;
}

void pesto::pass::ParamTilingRun::undo_tile_skewing(osl_scop_p &scop) {

	for (osl_statement_p stmt = scop->statement; stmt != nullptr; stmt = stmt->next) {
		auto skewed_dims = this->get_skewed_tiling_dimensions(stmt);
		if (!skewed_dims.has_value()) {
			continue;
		}

		logger_->info("Undoing tile skewing of dim {} and {}", skewed_dims->first, skewed_dims->second);
		osl_relation_p scat = stmt->scattering;

		osl_int_t one;
		osl_int_init_set_long(scat->precision, &one, 1);
		osl_int_t tmp;
		osl_int_init(scat->precision, &tmp);

		std::vector<int> first_non_zero_output_dims;
		std::vector<int> second_non_zero_output_dims;
		for (int i = 0; i < scat->nb_output_dims; i++) {
			if (osl_int_eq(scat->precision, scat->m[skewed_dims->first][1 + scat->nb_input_dims + i], one)) {
				first_non_zero_output_dims.push_back(i);
			}
			if (osl_int_eq(scat->precision, scat->m[skewed_dims->second][1 + scat->nb_input_dims + i], one)) {
				second_non_zero_output_dims.push_back(i);
			}
		}

		if (first_non_zero_output_dims.size() == 2 && second_non_zero_output_dims.size() == 1) {
			if (first_non_zero_output_dims[1] == second_non_zero_output_dims[0]) {
				osl_int_set_si(scat->precision,
							   &scat->m[skewed_dims->first][1 + scat->nb_input_dims + first_non_zero_output_dims[1]],
							   0);
			}
		}

		osl_int_clear(scat->precision, &tmp);
		osl_int_clear(scat->precision, &one);
	}
}

std::vector<std::unique_ptr<pesto::ptile::StmtGroup>> ParamTilingRun::compute_stmt_groups(CloogProgram *cloog_program,
																						  struct clast_root *root) {
	int stmt_count = 0;
	// this is a list of pointer of user statements in the clast
	// they will be freed with the clast root so no need for memory management
	// here
	struct clast_user_stmt **stmt = pesto_clast_get_user_stmt_list(&root->stmt, &stmt_count);
	std::vector<std::unique_ptr<StmtGroup>> stmt_groups;

	this->logger_->info("Found {} statements in clast", stmt_count);
	if (stmt_count == 0) {
		return stmt_groups;
	}

	// vector of all our statements
	// we will remove them from this vector as we process them
	std::vector<struct clast_user_stmt *> stmt_to_process;
	for (int i = 0; i < stmt_count; i++) {
		stmt_to_process.push_back(stmt[i]);
	}

	// remove all statements that are not tileable from the list of statement to process
	for (std::vector<struct clast_user_stmt *>::iterator it = stmt_to_process.begin(); it != stmt_to_process.end();) {
		struct clast_for *outermost_extern_for = pesto_clast_get_outermost_tiling_for(&(root->stmt), &((*it)->stmt));
		if (outermost_extern_for == NULL) {
			logger_->debug("stmt {} is not tileable, no for loop iterating over tile space found",
						   (*it)->statement->number);
			it = stmt_to_process.erase(it);
		} else {
			++it;
		}
	}

	// sort by clast depth
	// deeper last
	std::sort(stmt_to_process.begin(), stmt_to_process.end(),
			  [root](struct clast_user_stmt *a, struct clast_user_stmt *b) {
				  struct clast_for *a_parent_for = pesto_clast_get_parent_clast_for(&(root->stmt), &(a->stmt));
				  struct clast_for *b_parent_for = pesto_clast_get_parent_clast_for(&(root->stmt), &(b->stmt));

				  return pesto_clast_for_depth(&(root->stmt), a_parent_for) <
						 pesto_clast_for_depth(&(root->stmt), b_parent_for);
			  });

	this->logger_->info("{} statements are tiled", stmt_to_process.size());

	/*
		The algorithm is as follows:
		1. Take the first statement and create a group with it
		2. Mark the statement as processed
		3. For each statement that has not been processed yet
			1. If the statement has the same parent clast_for as the group
				1. Add the statement to the group
				2. Mark the statement as processed

	*/

	// while we have statements to process
	while (stmt_to_process.size() != 0) {
		// list of statements that have the same parent for
		// we pick a statement
		struct clast_user_stmt *stmt = stmt_to_process.back();
		// we mark it as processed
		stmt_to_process.pop_back();

		// get the parent for of the stmt
		struct clast_for *parent_for =
			pesto_clast_get_parent_clast_for((struct clast_stmt *)root, (struct clast_stmt *)stmt);

		// Check is this statement is inside a for loop
		if (parent_for == NULL) {
			// if not we skip it
			continue;
		}

		logger_->debug("parent for of stmt {} is {}", stmt->statement->number,
					   parent_for != NULL ? parent_for->iterator : "NULL");

		struct clast_for *outermost_extern_for = pesto_clast_get_outermost_tiling_for(&(root->stmt), &(stmt->stmt));
		if (outermost_extern_for == NULL) {
			logger_->debug("No for loop iterating over tile space found for stmt {}", stmt->statement->number);
			continue;
		}

		// the statement is inside a for loop
		// we create a group that will contain this statement and all the other statements inside the same for
		auto group = std::make_unique<StmtGroup>();
		group->stmts.push_back(stmt);
		group->stmt_parent_for = parent_for;
		group->id = stmt_groups.size();
		group->first_inner_for = NULL;
		group->outermost_for = outermost_extern_for;

		isl_set *parent_domain = isl_set_from_cloog_domain(parent_for->domain);

		for (struct clast_for *current_for = parent_for; current_for != NULL;
			 current_for =
				 pesto_clast_get_parent_clast_for((struct clast_stmt *)root, (struct clast_stmt *)current_for)) {

			isl_size current_ndim = isl_set_dim(isl_set_from_cloog_domain(current_for->domain), isl_dim_set);
			if (pesto_isl_set_is_tiling_dim(parent_domain, current_ndim - 1) == isl_bool_true) {
				group->first_inner_for = current_for;
				break;
			}
		}

		logger_->debug("first tiling for of group {} is {}", group->id,
					   group->first_inner_for != NULL ? group->first_inner_for->iterator : "NULL");

		// for each statement that has not been processed yet
		for (std::vector<struct clast_user_stmt *>::iterator it = stmt_to_process.begin();
			 it != stmt_to_process.end();) {
			bool is_add = false;
			for (struct clast_for *current_for =
					 pesto_clast_get_parent_clast_for((struct clast_stmt *)root, (struct clast_stmt *)*it);
				 current_for != nullptr; current_for = pesto_clast_get_parent_clast_for(
											 (struct clast_stmt *)root, (struct clast_stmt *)current_for)) {
				struct clast_for *stmt_outermost_extern_for =
					pesto_clast_get_outermost_tiling_for(&(root->stmt), &(current_for->stmt));
				logger_->debug("Comparing parent for of stmt {} with group {} parent for: {} vs {}",
							   (*it)->statement->number, group->id,
							   stmt_outermost_extern_for != NULL ? stmt_outermost_extern_for->iterator : "NULL",
							   group->outermost_for != NULL ? group->outermost_for->iterator : "NULL");
				if (stmt_outermost_extern_for == group->outermost_for) {
					logger_->debug("stmt {} has the same outermost tiling for as group {}, adding it to the group",
								   (*it)->statement->number, group->id);
				}
				if (current_for == group->first_inner_for) {
					is_add = true;
					break;
				}
			}
			if (is_add) {
				group->stmts.push_back(*it);
				it = stmt_to_process.erase(it);
			} else {
				++it;
			}
		}

		isl_set *group_domain = isl_set_copy(isl_set_from_cloog_domain(group->stmt_parent_for->domain));
		// define param names
		for (int i = 0; i < cloog_program->names->nb_parameters; i += 1) {
			group_domain = isl_set_set_dim_name(group_domain, isl_dim_param, i, cloog_program->names->parameters[i]);
		}

		for (isl_size i = 0; i < isl_set_n_dim(group_domain); i += 1) {
			group_domain = isl_set_set_dim_name(group_domain, isl_dim_set, i, cloog_program->names->scattering[i]);
		}
		group_domain = isl_set_coalesce(group_domain);

		if (logger_->level() <= spdlog::level::debug) {
			this->printer_ = isl_printer_set_output_format(this->printer_, ISL_FORMAT_ISL);
			this->printer_ = isl_printer_print_set(this->printer_, group_domain);
			char *str = isl_printer_get_str(this->printer_);
			this->printer_ = isl_printer_flush(this->printer_);
			this->logger_->debug("Computed group domain: {}", str);
			free(str);
			if (logger_->level() <= spdlog::level::trace) {
				this->printer_ = isl_printer_set_output_format(this->printer_, ISL_FORMAT_EXT_POLYLIB);
				this->printer_ = isl_printer_print_set(this->printer_, group_domain);
				str = isl_printer_get_str(this->printer_);
				this->printer_ = isl_printer_flush(this->printer_);
				this->logger_->debug("Computed group domain in polylib format: {}", str);
				free(str);
			}
		}
		isl_bool empty = isl_set_is_empty(group_domain);
		int tiling_dim_count = pesto_isl_set_count_tiling_dimensions(group_domain);
		isl_set_free(group_domain);

		if (empty == isl_bool_true || tiling_dim_count == 0) {
			continue;
		}

		// append group to the list of groups
		stmt_groups.push_back(std::move(group));
	}
	free(stmt);

	this->inserted_stmts_ = stmt_count;

	for (auto &group : stmt_groups) {
		this->logger_->debug("group {}", group->id);
		this->logger_->debug("parent for: {}", group->stmt_parent_for->iterator);
		this->logger_->debug("first tiling for: {}",
							 group->first_inner_for != NULL ? group->first_inner_for->iterator : "NULL");
		this->logger_->debug("outermost tiling for: {}",
							 group->outermost_for != NULL ? group->outermost_for->iterator : "NULL");
		this->logger_->debug("stmts: ");
		for (auto stmt : group->stmts) {
			this->logger_->debug("\t{}", stmt->statement->number);
		}
	}

	return stmt_groups;
}

void ParamTilingRun::tile_group(CloogProgram *cloog_program, CloogOptions *cloog_options, struct clast_root *root,
								StmtGroup &group) {
	isl_set *group_domain = isl_set_copy(isl_set_from_cloog_domain(group.stmt_parent_for->domain));

	logger_->debug("Tiling group {} ", group.id);

	int tiling_dim_count = pesto_isl_set_count_tiling_dimensions(group_domain);

	// if there are no tiled dimensions we can skip this group
	if (tiling_dim_count == 0) {
		this->logger_->debug("No tiled dimensions found in group");
		return;
	}

	if (group.tiling_data.empty()) {
		this->logger_->debug("group {} shares all its tiling dimensions with another group, skipping", group.id);
		isl_set_free(group_domain);
		return;
	}

	// Then for each outer for (from outer most to inner most)
	for (auto &data : group.tiling_data) {
		logger_->debug("Tiling for {} with outer iterator {} at depth {} ", data->id, data->outer_for->iterator,
					   data->tiling_depth);

		this->insert_statements(cloog_options, root, *data);
		this->replace_outer_for_bounds(group, *data);

		this->replace_inner_for_bounds(cloog_program, group, *data);
	}
	this->compute_trahrhe_domain(group);

	logger_->debug("Generating stmts for group {}", group.id);
	this->generate_statements(group);
	this->declare_group_variables(group);

	// then we need to handle the parallel loop and update openmp pragma
	this->update_omp_pragma(group);

	isl_set_free(group_domain);
}

void ParamTilingRun::associate_tiling_for(struct clast_root *root, StmtGroup &group) {
	for (auto *stmt : group.stmts) {
		for (struct clast_for *current_for = pesto_clast_get_parent_clast_for(&(root->stmt), &(stmt->stmt));
			 current_for != NULL; current_for = pesto_clast_get_parent_clast_for(&(root->stmt), &(current_for->stmt))) {

			struct clast_for *outer_for = pesto_clast_find_outer_tiling_for(&(root->stmt), current_for);
			if (outer_for == nullptr) {
				continue; /* not a point loop of a tiled dimension */
			}

			auto shared = this->shared_tiling_data_.find(outer_for);
			if (shared != this->shared_tiling_data_.end()) {
				group.inner_for_of.emplace(shared->second, current_for);
				auto &fors = shared->second->inner_fors;
				if (std::find(fors.begin(), fors.end(), current_for) == fors.end()) {
					fors.push_back(current_for);
				}

				bool is_owned =
					std::any_of(group.tiling_data.begin(), group.tiling_data.end(),
								[&](const std::unique_ptr<TilingData> &d) { return d.get() == shared->second; });
				if (!is_owned && std::find(group.borrowed_tiling_data.begin(), group.borrowed_tiling_data.end(),
										   shared->second) == group.borrowed_tiling_data.end()) {
					logger_->debug("group {} borrows tiling data '{}' from another group", group.id,
								   shared->second->inner_for->iterator);
					group.borrowed_tiling_data.push_back(shared->second);
				}
				continue;
			}

			auto data = std::make_unique<TilingData>();
			data->id = group.tiling_data.size();
			data->outer_for = outer_for;
			data->inner_for = current_for;
			data->inner_fors.push_back(current_for);

			this->shared_tiling_data_[outer_for] = data.get();
			group.inner_for_of.emplace(data.get(), current_for);
			group.tiling_data.push_back(std::move(data));
		}
	}

	// compute tiling depth for each tiling data
	for (auto &data : group.tiling_data) {
		data->tiling_depth = this->compute_data_tiling_depth(root, group, *data);

		// create name helper for this tiling data
		data->name_helper = std::make_unique<ptile::NameHelper>(data->tiling_depth, data->outer_for->iterator,
																data->inner_for->iterator);
		data->name_helper = std::make_unique<ptile::NameHelper>(data->tiling_depth, data->outer_for->iterator,
																data->inner_for->iterator);
		data->trahrhe_name_helper = std::make_unique<ptile::NameHelper>(data->tiling_depth, data->outer_for->iterator,
																		data->inner_for->iterator);
		data->trahrhe_name_helper->set_prefix("g" + std::to_string(group.id) + data->name_helper->get_separator() +
											  "id" + std::to_string(data->id));
	}

	// sort the tiling data by depth of the outer for
	std::sort(group.tiling_data.begin(), group.tiling_data.end(),
			  [](const std::unique_ptr<TilingData> &a, const std::unique_ptr<TilingData> &b) {
				  return a->tiling_depth < b->tiling_depth; // sort by depth of the outer for, ascending
			  });

	std::sort(group.tiling_data.begin(), group.tiling_data.end(),
			  [](const std::unique_ptr<TilingData> &a, const std::unique_ptr<TilingData> &b) {
				  return a->tiling_depth < b->tiling_depth;
			  });

	/* id must follow the sorted order, otherwise g<g>_id<n> has no relation to depth */
	for (size_t n = 0; n < group.tiling_data.size(); n++) {
		group.tiling_data[n]->id = n;
	}

	logger_->debug("Tiling data for group {}:", group.id);
	for (auto &data : group.tiling_data) {

		this->logger_->debug("\ttiling data {}:  outer for: {}, inner for: {}, depth: {}", data->id,
							 data->outer_for->iterator, data->inner_for->iterator, data->tiling_depth);
	}
}

void ParamTilingRun::push_tiling_type(TilingType type) {
	this->tiling_types_.push_back(type);
}

ParamTilingPass::TilingType ParamTilingRun::get_tiling_type(std::size_t depth) {
	// default is algebraic
	if (this->tiling_types_.size() == 0) {
		return TilingType::kAlgebraic;
	}
	if (depth < this->tiling_types_.size()) {
		return this->tiling_types_[depth];
	}
	// if the depth is greater than the number of tiling types
	// we return the last one
	return this->tiling_types_[this->tiling_types_.size() - 1];
}

void ParamTilingRun::insert_statements(CloogOptions *cloog_options, struct clast_root *root, TilingData &data) {
	struct clast_for *outer_for = data.outer_for;

	data.head_stmt_id = ++(this->inserted_stmts_);
	data.body_stmt_id = ++(this->inserted_stmts_);

	struct clast_user_stmt *header_stmt = pesto_clast_create_stmt(cloog_options, NULL, data.head_stmt_id);
	pesto_clast_insert_before((struct clast_stmt *)root, (struct clast_stmt *)outer_for,
							  (struct clast_stmt *)header_stmt);

	struct clast_user_stmt *body_stmt = pesto_clast_create_stmt(cloog_options, NULL, data.body_stmt_id);
	pesto_clast_insert_indepth((struct clast_stmt *)outer_for, (struct clast_stmt *)body_stmt);
}

void ParamTilingRun::replace_inner_for_bounds(CloogProgram *cloog_program, StmtGroup &group, TilingData &data) {
	for (struct clast_for *inner_for : data.inner_fors) {

		free_clast_expr(inner_for->LB);
		free_clast_expr(inner_for->UB);
		inner_for->LB = NULL;
		inner_for->UB = NULL;

		isl_set *domain = isl_set_copy(isl_set_from_cloog_domain(inner_for->domain));
		domain = this->drop_tiling_constraints(domain, group);

		isl_size ndim = isl_set_dim(domain, isl_dim_set);

		inner_for->LB = pesto_clast_bound_from_isl_set(cloog_program->names, domain, 0, ndim - 1);
		inner_for->UB = pesto_clast_bound_from_isl_set(cloog_program->names, domain, 1, ndim - 1);

		isl_set_free(domain);

		/* one fresh clast_name per sibling: clast nodes are owned by the tree
		 * and freed individually — sharing a pointer would double-free */
		auto lb_ptr = std::make_shared<std::string>(data.name_helper->inner_for_lb_name());
		struct clast_name *param_lb = new_clast_name(lb_ptr->c_str());
		this->names_.push_back(lb_ptr);

		auto ub_ptr = std::make_shared<std::string>(data.name_helper->inner_for_ub_name());
		struct clast_name *param_ub = new_clast_name(ub_ptr->c_str());
		this->names_.push_back(ub_ptr);

		if (inner_for->LB != NULL) {
			struct clast_reduction *red = new_clast_reduction(clast_red_max, 2);
			red->elts[0] = inner_for->LB;
			red->elts[1] = (struct clast_expr *)param_lb;
			inner_for->LB = (struct clast_expr *)red;
		} else {
			inner_for->LB = (struct clast_expr *)param_lb;
		}

		if (inner_for->UB != NULL) {
			struct clast_reduction *red = new_clast_reduction(clast_red_min, 2);
			red->elts[0] = inner_for->UB;
			red->elts[1] = (struct clast_expr *)param_ub;
			inner_for->UB = (struct clast_expr *)red;
		} else {
			inner_for->UB = (struct clast_expr *)param_ub;
		}
	}
}

void ParamTilingRun::replace_outer_for_bounds(StmtGroup &group, TilingData &data) {
	(void)group;

	struct clast_for *outer_for = data.outer_for;

	free_clast_expr(outer_for->LB);
	free_clast_expr(outer_for->UB);
	outer_for->LB = NULL;
	outer_for->UB = NULL;

	cloog_int_t zero;
	cloog_int_init(zero);
	outer_for->LB = (struct clast_expr *)new_clast_term(zero, NULL);

	auto ub_ptr = std::make_shared<std::string>(data.name_helper->outer_for_ub_name());
	outer_for->UB = (struct clast_expr *)new_clast_name(ub_ptr->c_str());
	this->names_.push_back(ub_ptr);
}

void ParamTilingRun::generate_statements(StmtGroup &group) {
	using StmtType = ptile::StmtType;

	for (auto &data : group.tiling_data) {
		this->logger_->debug("Generating statements... ({}, {})", data->head_stmt_id, data->body_stmt_id);
		ptile::ParamTilingCodegen codegen = this->get_codegen(group, *data);
		for (std::size_t i = 0; i < 2; ++i) {
			std::ostringstream oss;
			codegen.gen_stmt(oss, i == 0 ? StmtType::kHead : StmtType::kBody);
			this->statements_.push_back(
				std::make_pair(i == 0 ? data->head_stmt_id : data->body_stmt_id, std::string(oss.str())));
		}

		if (this->get_tiling_type(data->tiling_depth) == TilingType::kScheduled &&
			this->get_tiling_type(data->tiling_depth + 1) == TilingType::kScheduled) {
			// Every scheduled group adds its own init function; the template part is
			// include-guarded, so concatenating the groups is fine.
			codegen.set_endline("\n");
			std::ostringstream oss;
			codegen.gen_schedule_header_file(oss);
			this->schedule_header_ += oss.str();
		}
	}
}

isl_set *ParamTilingRun::drop_tiling_constraints(__isl_take isl_set *set, StmtGroup &group) {
	isl_set *res = isl_set_copy(set);
	isl_set_free(set);

	// we need to drop the constraints that are not related to the tiling
	// dimensions
	// but from the inner most to the outer most
	// so we sort the tiling_for pair by descending depth of the outer for
	auto all = group.all_tiling_data();
	for (auto riter = all.rbegin(); riter != all.rend(); ++riter) {
		auto *data = *riter;

		int ndim = isl_set_dim(isl_set_from_cloog_domain(data->outer_for->domain), isl_dim_set);

		res = isl_set_drop_constraints_involving_dims(res, isl_dim_set, ndim - 1, 1);
	}

	return res;
}

void ParamTilingRun::declare_variable(std::string var) {
	// we do not want to declare the same variable twice
	if (std::find(this->var_list_.begin(), this->var_list_.end(), var) != this->var_list_.end()) {
		return;
	}
	this->var_list_.push_back(var);
}

void ParamTilingRun::declare_group_variables(StmtGroup &group) {
	for (auto &data : group.tiling_data) {
		auto &name_helper = data->name_helper;

		this->declare_variable(name_helper->pc_max_name());
		this->declare_variable(name_helper->target_vol_name());
		this->declare_variable(name_helper->outer_for_ub_name());
		this->declare_variable(name_helper->inner_for_lb_name());
		this->declare_variable(name_helper->inner_for_ub_name());
	}
}

void ParamTilingRun::update_omp_pragma(StmtGroup &group) {
	// The parallel tile loop may be owned by another group (fused outer tile
	// loops): look at every enclosing level, and pick the outermost parallel one.
	TilingData *parallel_data = nullptr;
	for (auto *data : group.all_tiling_data()) {
		struct clast_for *outer_for = data->outer_for;
		logger_->debug("group {} depth {}: outer_for '{}' parallel={}", group.id, data->tiling_depth,
					   outer_for->iterator ? outer_for->iterator : "?",
					   (outer_for->parallel & CLAST_PARALLEL_OMP) ? "yes" : "no");
		if ((outer_for->parallel & CLAST_PARALLEL_OMP) &&
			(parallel_data == nullptr || data->tiling_depth < parallel_data->tiling_depth)) {
			parallel_data = data;
		}
	}

	// we could be doing sequential tiling
	if (parallel_data == nullptr) {
		return;
	}

	struct clast_for *parallel_for = parallel_data->outer_for;
	int tiling_depth = parallel_data->tiling_depth;
	bool is_owned = std::any_of(group.tiling_data.begin(), group.tiling_data.end(),
								[&](const std::unique_ptr<TilingData> &d) { return d.get() == parallel_data; });

	// The owner of the parallel level emits the directive; a borrowing group only
	// adds its own (deeper) variables to the private list of that same loop.
	if (is_owned) {
		parallel_for->parallel = CLAST_PARALLEL_OMP | CLAST_PARALLEL_USER;
		auto &name_helper = parallel_data->name_helper;

		std::string user_directive_str = "omp parallel for firstprivate(";
		user_directive_str += name_helper->outer_for_ub_name();
		if (this->get_tiling_type(tiling_depth) != TilingType::kRectangular) {
			user_directive_str += ", " + name_helper->pc_max_name();
			user_directive_str += ", " + name_helper->target_vol_name();
		}
		user_directive_str += ") \\\n";

		parallel_for->user_directive = strdup(user_directive_str.c_str());
	}

	// private variables
	std::string private_vars_str = parallel_for->private_vars ? std::string(parallel_for->private_vars) : "";
	free(parallel_for->private_vars);
	parallel_for->private_vars = nullptr;

	// Several groups can append to the same loop, and they share some names
	// (e.g. ub<outer it>, TARGET_VOL_L<depth>): OpenMP rejects duplicates.
	std::vector<std::string> present;
	{
		std::stringstream ss(private_vars_str);
		std::string tok;
		while (std::getline(ss, tok, ',')) {
			tok.erase(0, tok.find_first_not_of(" \t"));
			tok.erase(tok.find_last_not_of(" \t") + 1);
			if (!tok.empty()) {
				present.push_back(tok);
			}
		}
	}
	auto add_private = [&](const std::string &var) {
		if (std::find(present.begin(), present.end(), var) != present.end()) {
			return;
		}
		present.push_back(var);
		if (!private_vars_str.empty()) {
			private_vars_str += ", ";
		}
		private_vars_str += var;
	};

	if (is_owned) {
		add_private(parallel_data->name_helper->inner_for_lb_name());
		add_private(parallel_data->name_helper->inner_for_ub_name());

		if (this->get_tiling_type(tiling_depth) == TilingType::kScheduled &&
			this->get_tiling_type(tiling_depth - 1) == TilingType::kScheduled) {
			auto all = group.all_tiling_data();
			auto outer_it = std::find_if(all.begin(), all.end(),
										 [&](TilingData *d) { return d->tiling_depth == tiling_depth - 1; });
			assert(outer_it != all.end());
			add_private((*outer_it)->name_helper->inner_for_lb_name());
			add_private((*outer_it)->name_helper->inner_for_ub_name());
		}
	}

	for (auto &data : group.tiling_data) {
		if (data->tiling_depth <= tiling_depth) {
			continue;
		}
		auto &name_helper = *data->name_helper;
		add_private(name_helper.outer_for_ub_name());
		add_private(name_helper.pc_max_name());
		add_private(name_helper.target_vol_name());
		add_private(name_helper.inner_for_lb_name());
		add_private(name_helper.inner_for_ub_name());
	}

	parallel_for->private_vars = strdup(private_vars_str.c_str());
}

void ParamTilingRun::compute_trahrhe_domain(StmtGroup &group) {
	int max_tiling_depth = 0;
	for (auto &data : group.tiling_data) {
		max_tiling_depth = std::max(max_tiling_depth, data->tiling_depth);
	}

	isl_set *trahrhe_domain = isl_set_copy(group.untiled_domain);

	// remove scalar dims
	isl_size ndim = isl_set_dim(trahrhe_domain, isl_dim_set);
	for (isl_size i = 0; i < ndim; i++) {
		if (pesto_isl_set_is_dim_scalar(trahrhe_domain, i)) {
			trahrhe_domain = isl_set_remove_dims(trahrhe_domain, isl_dim_set, i, 1);
			i -= 1;
			ndim = isl_set_dim(trahrhe_domain, isl_dim_set);
		}
	}

	for (auto *it_data : group.all_tiling_data()) {
		trahrhe_domain = isl_set_set_dim_name(trahrhe_domain, isl_dim_set, it_data->tiling_depth,
											  it_data->trahrhe_name_helper->trahrhe_iterator_name().c_str());
	}

	isl_printer *printer = isl_printer_to_str(ctx_);

	printer = isl_printer_print_set(printer, trahrhe_domain);

	char *str = isl_printer_get_str(printer);

	logger_->debug("Computed trahrhe domain for group {}, trahrhe depth {}:\n\t{}", group.id, max_tiling_depth + 1,
				   str);

	this->trahrhe_domain_list_.push_back(std::make_pair(max_tiling_depth + 1, std::string(str)));

	free(str);
	isl_printer_free(printer);

	isl_set_free(trahrhe_domain);
}

__isl_give isl_set *ParamTilingRun::remove_tiling_dimensions(StmtGroup &group, __isl_take isl_set *domain) {

	// assert(ndim <= group.tilingData.size());
	isl_ctx *ctx = isl_set_get_ctx(domain);
	isl_options_set_on_error(ctx, ISL_ON_ERROR_ABORT);

	// remove scalar dims
	for (int i = 0; i < isl_set_dim(domain, isl_dim_set); i++) {
		if (pesto_isl_set_is_dim_scalar(domain, i)) {
			domain = isl_set_remove_dims(domain, isl_dim_set, i, 1);
			i -= 1;
		}
	}

	// we are going to build a map
	// that will transform the current dimensions to keep only the tiled
	// dimensions in the order of the tiling iterators
	isl_space *space = isl_set_get_space(domain);
	isl_map *trans = isl_map_universe(space);

	// we move all dimensions to input dimensions
	trans = isl_map_move_dims(trans, isl_dim_in, 0, isl_dim_set, 0, isl_map_dim(trans, isl_dim_set));

	for (int i = 0; i < isl_map_dim(trans, isl_dim_in); i += 1) {
		int inner_idx = -1;
		bool should_skip = false;
		// look if this dimension corresponds to an inner tiling iterator
		for (auto *it_data : group.all_tiling_data()) {
			int it_outer_idx = isl_map_find_dim_by_name(trans, isl_dim_in, it_data->outer_for->iterator);
			int it_inner_idx = isl_map_find_dim_by_name(trans, isl_dim_in, group.inner_for(it_data)->iterator);
			if (it_inner_idx != -1 && it_outer_idx == i) {
				inner_idx = it_inner_idx;
				should_skip = false;
				break;
			}
			if (it_inner_idx == i) {
				should_skip = true;
				break;
			}
		}

		if (should_skip) {
			continue;
		}
		// we add a new output dim
		trans = isl_map_add_dims(trans, isl_dim_out, 1);
		int out_idx = isl_map_dim(trans, isl_dim_out) - 1;

		isl_constraint *cst = isl_constraint_alloc_equality(isl_local_space_from_space(isl_map_get_space(trans)));
		cst = isl_constraint_set_coefficient_si(cst, isl_dim_in, inner_idx != -1 ? inner_idx : i, -1);
		cst = isl_constraint_set_coefficient_si(cst, isl_dim_out, out_idx, 1);

		trans = isl_map_add_constraint(trans, cst);

		trans = isl_map_set_dim_name(trans, isl_dim_out, out_idx,
									 isl_map_get_dim_name(trans, isl_dim_in, inner_idx != -1 ? inner_idx : i));
	}

	// for (auto &itData : group.tilingData) {
	// 	isl_constraint *cst = isl_constraint_alloc_equality(isl_local_space_from_space(isl_map_get_space(trans)));

	// 	int in_idx = isl_map_find_dim_by_name(trans, isl_dim_in, itData->inner_for->iterator);

	// 	cst = isl_constraint_set_coefficient_si(cst, isl_dim_in, in_idx, -1);
	// 	cst = isl_constraint_set_coefficient_si(cst, isl_dim_out, itData->tiling_depth, 1);

	// 	trans = isl_map_add_constraint(trans, cst);

	// 	trans = isl_map_set_dim_name(trans, isl_dim_out, itData->tiling_depth,
	// 								 isl_map_get_dim_name(trans, isl_dim_in, in_idx));
	// }

	assert(!isl_map_is_empty(trans));

	// apply the map to original domain
	isl_set *out = isl_set_apply(domain, trans);

	assert(!isl_set_is_empty(out));

	return out;
}

__isl_give isl_set *ParamTilingRun::move_non_tiled_dimensions_to_parameters(__isl_take isl_set *set, StmtGroup &group) {
	isl_set *domain = isl_set_copy(set);
	isl_set_free(set);
	size_t count = 0;

	isl_size ndim = isl_set_dim(domain, isl_dim_set);
	// TODO: move untiled dimensions as parameters
	for (isl_size i = 0; i < ndim; i++) {
		// ignore scalar dim
		if (pesto_isl_set_is_dim_scalar(domain, i)) {
			continue;
		}
		if (!isl_set_involves_dims(domain, isl_dim_set, i, 1)) {
			continue;
		}
		bool should_move = true;
		int innermost_outer_tiling_dim_idx = 0;
		// search if this dimension is tiled
		for (auto *it_data : group.all_tiling_data()) {
			int in_idx = -1;
			in_idx = isl_set_find_dim_by_name(domain, isl_dim_set, group.inner_for(it_data)->iterator);

			if (in_idx == i) {
				should_move = false;
				break;
			}
			int out_idx = isl_set_find_dim_by_name(domain, isl_dim_set, it_data->outer_for->iterator);
			innermost_outer_tiling_dim_idx = std::max(innermost_outer_tiling_dim_idx, out_idx);
			if (i == out_idx) {
				should_move = false;
				break;
			}
		}
		if (i > innermost_outer_tiling_dim_idx) {
			continue;
		}
		// if the dimension is tiled we keep it as it is
		if (!should_move) {
			continue;
		}

		this->logger_->debug("dim {}({}) will be moved to param ", isl_set_get_dim_name(domain, isl_dim_set, i), i);
		isl_size npar = isl_set_dim(domain, isl_dim_param);
		domain = isl_set_move_dims(domain, isl_dim_param, npar, isl_dim_set, i, 1);
		i -= 1;
		ndim = isl_set_dim(domain, isl_dim_set);
		count += 1;
	}

	group.moved_dimensions_count = count;
	return domain;
}

pesto::ptile::ParamTilingCodegen ParamTilingRun::get_codegen(StmtGroup &group, TilingData &data) {
	ptile::ParamTilingCodegen codegen(group, data, isl_set_copy(group.untiled_domain));
	codegen.set_bound_compute_method(options_.bound_compute_method);
	codegen.set_bound_correction_strategy(options_.bound_correction_strategy);
	codegen.set_tiling_type(this->get_tiling_type(data.tiling_depth));
	if (options_.volume_check_threshold.has_value() && !options_.volume_check_threshold.value().empty()) {
		codegen.set_volume_check_threshold(options_.volume_check_threshold.value());
	}

	if (options_.volume_check_trigger == VolumeCheckTrigger::kAlways) {
		codegen.set_volume_check_strategy(options_.volume_check_strategy);
	} else if (options_.volume_check_trigger == VolumeCheckTrigger::kFirstOuterIteratorDependency) {
		size_t moved_dim_count = group.moved_dimensions_count;
		this->logger_->debug("Moved dimensions count: {}", moved_dim_count);
		if (moved_dim_count == 0) {
			codegen.set_volume_check_strategy(VolumeCheckStrategy::kNoCheck);
		} else {
			bool is_first_dependency = true;
			for (auto &tdata : group.tiling_data) {
				if (tdata->tiling_depth >= data.tiling_depth) {
					continue;
				}
				size_t i_moved_dim_count = group.moved_dimensions_count;
				if (i_moved_dim_count > 0) {
					is_first_dependency = false;
					break;
				}
			}
			if (is_first_dependency) {
				codegen.set_volume_check_strategy(options_.volume_check_strategy);
				this->logger_->debug("Volume check strategy triggered !");
			} else {
				codegen.set_volume_check_strategy(VolumeCheckStrategy::kNoCheck);
				this->logger_->debug("Volume check strategy not triggered !");
			}
		}
	}
	return codegen;
}

void ParamTilingRun::clear_tiling_types() {
	this->tiling_types_.clear();
}

void ParamTilingRun::compute_tiling_data_bound_expr(CloogProgram *cloog_program, StmtGroup &group, TilingData &data) {
	using ptile::NameHelper;
	(void)cloog_program;

	isl_set *domain = isl_set_copy(group.untiled_domain);

	logger_->debug("computeTilingDataBoundExpr: group {} id {} depth {} outer '{}' inner '{}'", group.id, data.id,
				   data.tiling_depth, data.outer_for->iterator, data.inner_for->iterator);

	/* Enclosing tiled dimensions are confined to their tile: lbX <= tX <= ubX.
	 * Add lbX/ubX as PARAMETERS, constrain tX, then PROJECT tX out.
	 *
	 * Do NOT simply rename tX to lbX for the lower bound and to ubX for the
	 * upper bound: that silently assumes tX appears with a positive coefficient.
	 * knuth has "t7 >= 2 - t5" (negative coefficient), where the minimum of t7
	 * over the tile is reached at t5 = ubt5, not lbt5. Fourier-Motzkin picks the
	 * right extremum from the sign; a rename cannot. */
	int my_dim = isl_set_find_dim_by_name(domain, isl_dim_set, data.inner_for->iterator);
	if (my_dim < 0) {
		logger_->error("computeTilingDataBoundExpr: dim '{}' not found in untiled domain", data.inner_for->iterator);
		isl_set_free(domain);
		return;
	}

	for (isl_size i = isl_set_dim(domain, isl_dim_set) - 1; i >= 0; i -= 1) {

		if (i == my_dim) {
			continue; /* the dimension we are computing bounds for */
		}

		if (i < my_dim) {
			/* Enclosing dimension: it is confined to its tile. Add lbX <= tX <= ubX
			 * as parameters BEFORE eliminating tX, so our bounds are expressed in
			 * terms of the tile, not of tX's full range.
			 *
			 * Do NOT rename tX to lbX (resp. ubX) for the lower (resp. upper) bound:
			 * that silently assumes tX has a positive coefficient. knuth has
			 * "t7 >= 2 - t5", where min(t7) over the tile is reached at t5 = ubt5.
			 * Fourier-Motzkin picks the right extremum from the sign; a rename cannot. */
			auto all = group.all_tiling_data();
			auto it = std::find_if(all.begin(), all.end(), [&](const TilingData *d) {
				return isl_set_find_dim_by_name(domain, isl_dim_set, group.inner_for(d)->iterator) == i;
			});

			if (it != all.end()) {
				const std::string lb_name = (*it)->name_helper->inner_for_lb_name();
				const std::string ub_name = (*it)->name_helper->inner_for_ub_name();

				isl_size nparam = isl_set_dim(domain, isl_dim_param);
				domain = isl_set_add_dims(domain, isl_dim_param, 2);
				domain = isl_set_set_dim_name(domain, isl_dim_param, nparam, lb_name.c_str());
				domain = isl_set_set_dim_name(domain, isl_dim_param, nparam + 1, ub_name.c_str());

				isl_local_space *ls = isl_local_space_from_space(isl_set_get_space(domain));

				/* tX - lbX >= 0 */
				isl_constraint *c_lb = isl_constraint_alloc_inequality(isl_local_space_copy(ls));
				c_lb = isl_constraint_set_coefficient_si(c_lb, isl_dim_set, i, 1);
				c_lb = isl_constraint_set_coefficient_si(c_lb, isl_dim_param, nparam, -1);
				domain = isl_set_add_constraint(domain, c_lb);

				/* ubX - tX >= 0 */
				isl_constraint *c_ub = isl_constraint_alloc_inequality(isl_local_space_copy(ls));
				c_ub = isl_constraint_set_coefficient_si(c_ub, isl_dim_set, i, -1);
				c_ub = isl_constraint_set_coefficient_si(c_ub, isl_dim_param, nparam + 1, 1);
				domain = isl_set_add_constraint(domain, c_ub);

				isl_local_space_free(ls);
			}
		}

		/* Every other dimension goes too — inner tiled ones AND untiled ones (t9).
		 * Leaving them in lets isl express our bounds in terms of them. */
		domain = isl_set_project_out(domain, isl_dim_set, i, 1);
		if (i < my_dim) {
			my_dim -= 1;
		}
	}

	isl_printer *printer = isl_printer_to_str(this->ctx_);
	printer = isl_printer_set_output_format(printer, ISL_FORMAT_C);

	isl_pw_aff *lb = pesto_isl_set_dim_lower_bound(isl_set_copy(domain), my_dim);
	isl_pw_aff *ub = pesto_isl_set_dim_upper_bound(isl_set_copy(domain), my_dim);

	printer = isl_printer_print_pw_aff(printer, lb);
	char *lb_str = isl_printer_get_str(printer);
	printer = isl_printer_flush(printer);

	printer = isl_printer_print_pw_aff(printer, ub);
	char *ub_str = isl_printer_get_str(printer);
	printer = isl_printer_flush(printer);

	data.inner_for_lb_expr = std::string(lb_str);
	data.inner_for_ub_expr = std::string(ub_str);

	logger_->debug("  '{}' bounds: LB = {}   UB = {}", data.inner_for->iterator, data.inner_for_lb_expr,
				   data.inner_for_ub_expr);

	free(lb_str);
	free(ub_str);
	isl_pw_aff_free(lb);
	isl_pw_aff_free(ub);
	isl_printer_free(printer);
	isl_set_free(domain);
}

int ParamTilingRun::compute_data_tiling_depth(struct clast_root *root, StmtGroup &group, TilingData &data) {
	int depth = 0;

	auto count_if_encloses = [&](TilingData *it_data) {
		if (it_data->outer_for == data.outer_for) {
			return;
		}
		/* rooted at the CLAST root, not at group.outermost_for: a borrowed tiling
		 * dimension lives outside this group's subtree and would never be found. */
		if (pesto_clast_is_parent_clast_for(&(root->stmt), it_data->outer_for, data.outer_for)) {
			depth += 1;
		}
	};

	for (auto &it_data : group.tiling_data) {
		count_if_encloses(it_data.get());
	}
	for (auto *it_data : group.borrowed_tiling_data) {
		count_if_encloses(it_data);
	}

	return depth;
}

void ParamTilingRun::compute_untiled_domain(CloogProgram *cloog_program, StmtGroup &group) {
	logger_->debug("Computing untiled domain for group {}", group.id);

	isl_set *inner_domain = isl_set_copy(isl_set_from_cloog_domain(group.stmt_parent_for->domain));

	assert(inner_domain != nullptr);

	// define param names
	for (int i = 0; i < cloog_program->names->nb_parameters; i += 1) {
		inner_domain = isl_set_set_dim_name(inner_domain, isl_dim_param, i, cloog_program->names->parameters[i]);
	}

	for (isl_size i = 0; i < isl_set_n_dim(inner_domain); i += 1) {
		inner_domain = isl_set_set_dim_name(inner_domain, isl_dim_set, i, cloog_program->names->scattering[i]);
	}

	// move non tiled dimensions to parameters
	inner_domain = this->move_non_tiled_dimensions_to_parameters(inner_domain, group);

	inner_domain = this->remove_tiling_dimensions(group, inner_domain);

	assert(inner_domain != nullptr || "inner domain is null");
	assert(!isl_set_is_empty(inner_domain));

	if (logger_->level() <= spdlog::level::debug) {
		isl_printer *printer = isl_printer_to_str(ctx_);
		printer = isl_printer_print_set(printer, inner_domain);
		char *str = isl_printer_get_str(printer);
		logger_->debug("Untiled domain of group {}:\n{}", group.id, str);
		isl_printer_free(printer);
		free(str);
	}

	group.untiled_domain = inner_domain;
}

void ParamTilingRun::check_group_coverage(struct clast_root *root, StmtGroup &group) {
	isl_set *counted = isl_set_from_cloog_domain(group.stmt_parent_for->domain);

	// The tiled dimensions, and the ones enclosing them, are the first
	// `tiledPrefix` scattering dimensions.
	isl_size tiled_prefix = 0;
	std::set<isl_size> tile_dims;
	for (auto *data : group.all_tiling_data()) {
		tiled_prefix =
			std::max(tiled_prefix, isl_set_dim(isl_set_from_cloog_domain(group.inner_for(data)->domain), isl_dim_set));
		tile_dims.insert(isl_set_dim(isl_set_from_cloog_domain(data->outer_for->domain), isl_dim_set) - 1);
	}

	for (auto *stmt : group.stmts) {
		struct clast_for *parent = pesto_clast_get_parent_clast_for(&(root->stmt), &(stmt->stmt));
		if (parent == nullptr || parent == group.stmt_parent_for) {
			continue;
		}
		isl_set *stmt_domain = isl_set_from_cloog_domain(parent->domain);
		isl_size n = std::min({tiled_prefix, isl_set_dim(stmt_domain, isl_dim_set), isl_set_dim(counted, isl_dim_set)});

		isl_set *mine = isl_set_prefix(stmt_domain, n);
		isl_set *covered = isl_set_prefix(counted, n);

		// Statement-ordering dimensions are constants that differ between
		// statements: they say nothing about the iterations. The tile loops are
		// replaced by parametric ones: only their point loops matter.
		for (isl_size i = n - 1; i >= 0; i -= 1) {
			if (tile_dims.count(i) != 0 || pesto_isl_set_is_dim_scalar(mine, i) == isl_bool_true ||
				pesto_isl_set_is_dim_scalar(covered, i) == isl_bool_true) {
				mine = isl_set_project_out(mine, isl_dim_set, i, 1);
				covered = isl_set_project_out(covered, isl_dim_set, i, 1);
			}
		}

		isl_bool subset = isl_set_is_subset(mine, covered);
		isl_set_free(mine);
		isl_set_free(covered);

		if (subset != isl_bool_true) {
			std::string msg = "Parameter tiling: statement " + std::to_string(stmt->statement->number) +
							  " runs on iterations of the tiled loops where statement " +
							  std::to_string(group.stmts.front()->statement->number) +
							  " does not, and the tile bounds are computed from the latter only: the "
							  "first iterations would be skipped. param-tiling does not support this scop.";
			this->logger_->error(msg);
			throw std::runtime_error(msg);
		}
	}
}

void ParamTilingRun::check_stale_tile_references(struct clast_root *root) {
	std::set<struct clast_for *> rewritten_fors;
	for (auto &[outerFor, data] : this->shared_tiling_data_) {
		rewritten_fors.insert(outerFor);
		rewritten_fors.insert(data->inner_fors.begin(), data->inner_fors.end());
	}

	auto fail = [this](const char *what, const char *iterator) {
		std::string msg = std::string("Parameter tiling: ") + what + " uses the tile loop iterator '" + iterator +
						  "', which counts parametric tiles once the loop is rewritten. param-tiling does not "
						  "support this scop.";
		this->logger_->error(msg);
		throw std::runtime_error(msg);
	};

	// `inScope`: iterators of the enclosing tile loops that the pass rewrites.
	std::function<void(struct clast_stmt *, std::set<std::string>)> visit = [&](struct clast_stmt *stmt,
																				std::set<std::string> in_scope) {
		for (; stmt != nullptr; stmt = stmt->next) {
			if (CLAST_STMT_IS_A(stmt, stmt_for)) {
				auto *loop = (struct clast_for *)stmt;
				std::set<std::string> body_scope = in_scope;
				if (rewritten_fors.count(loop) == 0) {
					for (auto *bound : {loop->LB, loop->UB}) {
						if (const char *it = clast_expr_used_name(bound, in_scope)) {
							fail(("the bounds of loop '" + std::string(loop->iterator) + "'").c_str(), it);
						}
					}
				}
				if (this->shared_tiling_data_.count(loop) != 0) {
					body_scope.insert(loop->iterator);
				}
				visit(loop->body, body_scope);
			} else if (CLAST_STMT_IS_A(stmt, stmt_guard)) {
				auto *guard = (struct clast_guard *)stmt;
				for (int i = 0; i < guard->n; i += 1) {
					for (auto *side : {guard->eq[i].LHS, guard->eq[i].RHS}) {
						if (const char *it = clast_expr_used_name(side, in_scope)) {
							fail("a statement guard", it);
						}
					}
				}
				visit(guard->then, in_scope);
			} else if (CLAST_STMT_IS_A(stmt, stmt_block)) {
				visit(((struct clast_block *)stmt)->body, in_scope);
			} else if (CLAST_STMT_IS_A(stmt, stmt_ass)) {
				if (const char *it = clast_expr_used_name(((struct clast_assignment *)stmt)->RHS, in_scope)) {
					fail("an assignment", it);
				}
			}
			// Statement substitutions are not checked: Pluto adds its tile indices
			// as statement iterators, so they legitimately use the tile loop
			// iterators, and the statement bodies do not read them.
		}
	};

	visit(&(root->stmt), {});
}

pesto::ptile::StmtGroup::~StmtGroup() {
	if (this->untiled_domain != nullptr) {
		isl_set_free(this->untiled_domain);
	}
}
