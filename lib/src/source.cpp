/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/source.hpp>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <regex>
#include <set>
#include <stdexcept>
#include <typeindex>
#include <vector>

#include <clan/clan.h>
#include <osl/osl.h>

#include <spdlog/fmt/ranges.h>

#include <pesto/byproduct/HeaderFile.hpp>
#include <pesto/byproduct/OutputSourceFile.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/log/logging.hpp>
#include <pesto/metadata/FileInfo.hpp>
#include <pesto/metadata/Macro.hpp>
#include <pesto/metadata/SourceRegion.hpp>
#include <pesto/metadata/VarDecl.hpp>
#include <pesto/util/TemporaryDirectory.hpp>

#include "util/Process.hpp"

namespace pesto {

namespace {

std::shared_ptr<spdlog::logger> logger() {
	return log::get_logger("source");
}

/* The metadata of type T, or an empty one: a pipeline may not have needed it. */
template <class T> const T &metadata_or_empty(const Bundle &bundle) {
	static const T kEmpty{};
	return bundle.metadata.has<T>() ? bundle.metadata.get<T>() : kEmpty;
}

std::optional<std::filesystem::path> output_source_file(const Bundle &bundle) {
	for (auto &byproduct : bundle.byproducts()) {
		auto &product = *byproduct;
		if (std::type_index(typeid(product)) == std::type_index(typeid(byproduct::OutputSourceFile))) {
			return dynamic_cast<byproduct::OutputSourceFile &>(product).path();
		}
	}
	return std::nullopt;
}

/* The generated code, preceded by the macros to expand and the variable declarations. */
void write_preprocessor_input_file(const Bundle &bundle, const std::filesystem::path &generated,
								   const std::filesystem::path &target) {
	std::ofstream out(target);
	if (!out.is_open()) {
		throw std::runtime_error("Could not open preprocessor input for writing: " + target.string());
	}

	/* write macros that must be preprocessed */
	/* ususally statements macros */
	const auto &macro = metadata_or_empty<metadata::Macro>(bundle);
	for (auto &macro_line : macro.preprocessed_list) {
		out << macro_line << std::endl;
	}

	/* write variable declarations */
	const auto &var_decl = metadata_or_empty<metadata::VarDecl>(bundle);
	out << "/* Variable declarations */" << std::endl;
	for (auto &var_id : var_decl.vars()) {
		out << var_decl.type_name << " " << var_id << ";" << std::endl;
	}

	/* copy rest of the bundle output file content */
	std::ifstream bundle_output(generated);
	if (!bundle_output.is_open()) {
		throw std::runtime_error("Could not read generated source: " + generated.string());
	}
	std::string line;
	while (std::getline(bundle_output, line)) {
		out << line << std::endl;
	}

	out.close();
	if (bundle_output.bad() || !out) {
		throw std::runtime_error("Failed to write preprocessor input: " + target.string());
	}
}

void run_preprocessor(const std::string &preprocessor, const std::filesystem::path &input,
					  const std::filesystem::path &output) {
	using namespace pesto::util;
	std::vector<std::string> cmd = {preprocessor, "-E", "-P", input.string()};
	auto result = Process{}
					  .command(cmd)
					  .stdout_to(process::RedirectTo::file(output.string()))
					  .stderr_to(process::RedirectTo::inherit())
					  .run();

	if (result.exit_code != 0) {
		logger()->error("Preprocessing failed: exit code {}", result.exit_code);
		logger()->error("Command: {}", fmt::join(cmd, " "));
		throw std::runtime_error("Generated code preprocessing failed");
	}
}

/* Copies `input`, replacing the scop region with `generated_code`, to `output`. */
void sandwich_code(const std::filesystem::path &input, const std::filesystem::path &output,
				   const std::filesystem::path &generated_code, const metadata::SourceRegion &region,
				   const Bundle &bundle) {
	if (region.line_start < 1 || region.line_end < region.line_start || region.indent < 0) {
		throw std::runtime_error("Invalid scop source coordinates");
	}
	std::ifstream input_file(input);
	std::ifstream generated_file(generated_code);

	if (!input_file.is_open()) {
		throw std::runtime_error("Could not read input file: " + input.string());
	}
	if (!generated_file.is_open()) {
		throw std::runtime_error("Could not read generated code: " + generated_code.string());
	}
	// Stage beside the destination so publishing is one rename on the same filesystem.
	util::TemporaryDirectory staging(output.has_parent_path() ? output.parent_path() : ".");
	const auto staged_output = staging.path() / output.filename();
	std::ofstream output_file(staged_output);
	if (!output_file.is_open()) {
		throw std::runtime_error("Could not open output for writing: " + output.string());
	}
	output_file.exceptions(std::ios::badbit | std::ios::failbit);

	/* write header includes if any */
	for (auto &byproduct : bundle.byproducts()) {
		auto &product = *byproduct;
		if (std::type_index(typeid(product)) == std::type_index(typeid(byproduct::HeaderFile))) {
			auto &header_product = dynamic_cast<byproduct::HeaderFile &>(product);
			output_file << "#include \"" << header_product.path().filename().string() << "\"" << std::endl;
		}
	}

	/* write macros that are not preprocessed */
	const auto &macro = metadata_or_empty<metadata::Macro>(bundle);
	for (auto &macro_line : macro.non_processed_list) {
		output_file << macro_line << std::endl;
	}

	/* copy original file, replacing the scop section with the generated code.
	   clan's coordinates are asymmetric: line_start is the line after `#pragma scop`,
	   line_end is the `#pragma endscop` line itself. The scop pragma line is dropped
	   only when it really is one, so unexpected coordinates never eat a source line. */
	static const std::regex kScopPragma(R"(^\s*#\s*pragma\s+scop\b.*)");
	const long int pragma_line = region.line_start - 1;
	std::string line;
	long int current_line = 1;
	while (std::getline(input_file, line)) {
		if (current_line == pragma_line && std::regex_match(line, kScopPragma)) {
			current_line++;
			continue;
		}
		if (current_line == region.line_start) {
			// Generated iterators must not redeclare variables in the surrounding function.
			output_file << std::string(region.indent, ' ') << "{" << std::endl;
			std::string gen_line;
			while (std::getline(generated_file, gen_line)) {
				output_file << std::string(region.indent + 4, ' ') << gen_line << std::endl;
			}
			output_file << std::string(region.indent, ' ') << "}" << std::endl;
		}
		if (current_line > region.line_end || current_line < region.line_start) {
			output_file << line << std::endl;
		}
		current_line++;
	}

	if (input_file.bad() || generated_file.bad() || current_line <= region.line_end) {
		throw std::runtime_error("Could not assemble output from the scop source coordinates");
	}
	output_file.close();
	std::filesystem::rename(staged_output, output);
}

void run_formatter(const std::string &formatter, const std::filesystem::path &target) {
	using namespace pesto::util;
	std::vector<std::string> cmd = {formatter, "-i", target.string()};
	process::Result result =
		Process{}.command(cmd).stdout_to(process::RedirectTo::null()).stderr_to(process::RedirectTo::null()).run();

	logger()->debug("Running formatter command: {}", fmt::join(cmd, " "));

	if (result.exit_code != 0) {
		logger()->warn("Code formatting failed: exit code {}", result.exit_code);
		logger()->warn("Command: {}", fmt::join(cmd, " "));
	}
}

} // namespace

Bundle read_source(const std::filesystem::path &input_c, const std::filesystem::path &output_c) {
	FILE *in = fopen(input_c.c_str(), "r");
	if (in == nullptr) {
		throw std::runtime_error("Could not open input file " + input_c.string());
	}

	logger()->info("Running clan on '{}'", input_c.string());

	clan_options_p clan_options = clan_options_malloc();
	clan_options->name = strdup(input_c.c_str());
	osl_scop_p scop = clan_scop_extract(in, clan_options);
	clan_options_free(clan_options);
	fclose(in);
	if (scop == nullptr) {
		throw std::runtime_error("Clan found no scop in " + input_c.string());
	}

	Bundle bundle(std::make_unique<ir::OpenScopIR>(scop)); // owns the scop from here on
	if (scop->next) {
		throw std::invalid_argument("Only one scop region per input file is supported");
	}
	if (!scop->statement) {
		throw std::invalid_argument("The scop region contains no statements to transform");
	}

	bundle.metadata.set(metadata::FileInfo{input_c, output_c});

	auto *coordinates = static_cast<osl_coordinates_p>(osl_generic_lookup(scop->extension, OSL_URI_COORDINATES));
	if (coordinates == nullptr) {
		logger()->warn("Scop does not contain coordinates, cannot run codegen");
	} else {
		bundle.metadata.set(
			metadata::SourceRegion{coordinates->line_start, coordinates->line_end, coordinates->indent});
	}
	return bundle;
}

void emit_source(const Bundle &bundle, const EmitOptions &options) {
	auto generated = output_source_file(bundle);
	if (!generated.has_value()) {
		throw std::runtime_error("No generated source in the bundle: end the pipeline with a code generation pass");
	}
	logger()->info("Generated output file: {}", generated->string());
	if (!bundle.metadata.has<metadata::FileInfo>() || !bundle.metadata.has<metadata::SourceRegion>()) {
		throw std::runtime_error("Source code generation requires C input with scop coordinates");
	}
	const auto &file_info = bundle.metadata.get<metadata::FileInfo>();
	const auto &region = bundle.metadata.get<metadata::SourceRegion>();

	/* intermediate files, removed at the end */
	std::set<std::filesystem::path> garbage_files;

	std::filesystem::path processing_file = generated.value();
	garbage_files.insert(processing_file);

	const auto &macro = metadata_or_empty<metadata::Macro>(bundle);
	if (!macro.preprocessed_list.empty()) {
		std::filesystem::path pp_file_input =
			processing_file.parent_path() / (processing_file.stem().string() + ".in.c");
		logger()->info("Writing preprocessor input file '{}'", pp_file_input.string());
		write_preprocessor_input_file(bundle, processing_file, pp_file_input);
		garbage_files.insert(pp_file_input);

		logger()->info("Running preprocessor on file '{}'", pp_file_input.string());
		std::filesystem::path pp_file_output =
			processing_file.parent_path() / (processing_file.stem().string() + ".pre");
		run_preprocessor(options.preprocessor, pp_file_input, pp_file_output);
		garbage_files.insert(pp_file_output);

		processing_file = pp_file_output;
	}

	/* copy the input file until the scop region, then the generated code, then the rest */
	sandwich_code(file_info.input, file_info.output, processing_file, region, bundle);

	if (options.formatter.has_value()) {
		logger()->info("Formatting generated code with '{}'", options.formatter.value());
		run_formatter(options.formatter.value(), file_info.output);
	}

	for (const auto &file : garbage_files) {
		if (std::filesystem::exists(file)) {
			logger()->debug("Removing file: {} ({})", file.string(), std::filesystem::remove(file));
		}
	}
}

} // namespace pesto
