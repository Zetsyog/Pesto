/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <clan/clan.h>
#include <osl/osl.h>

#include "CLI.hpp"
#include "Options.hpp"
#include "PassBuilder.hpp"
#include "util/Process.hpp"
#include <pesto/pesto.hpp>
#include <pesto/util/TemporaryDirectory.hpp>

#include <spdlog/fmt/ranges.h>

#include <cstring>
#include <fstream>
#include <regex>

using pesto::CLI;

CLI::CLI() : pp_command_("gcc"), format_command_("clang-format") {
	logger_ = pesto::log::get_logger("pesto-cli");
}

void CLI::print_usage(std::ostream &out) {
	out << "Usage: pesto [options] <input file>" << std::endl;
	out << "Options:" << std::endl;
	out << "\t"
		<< "--readscop"
		<< "\t\t"
		<< "Input file is openscop format" << std::endl;
	out << "\t"
		<< "--config,-c <file>"
		<< "\t\t"
		<< "Specify a JSON configuration file" << std::endl;
	out << "\t"
		<< "--output,-o <file>"
		<< "\t\t"
		<< "Set output file path" << std::endl;
	out << "\t"
		<< "--indent,-i"
		<< "\t\t"
		<< "Format generated code" << std::endl;
	out << "\t"
		<< "--debug"
		<< "\t\t\t"
		<< "Enable debug mode (more verbose output, keep intermediate files...)" << std::endl;
	out << "\t"
		<< "--quiet,-q"
		<< "\t\t"
		<< "Only print warnings and errors" << std::endl;
	out << "\t"
		<< "--help,-h"
		<< "\t\t"
		<< "Print this help message" << std::endl;
	out << "\t"
		<< "--version,-v"
		<< "\t\t"
		<< "Print the version number" << std::endl;
}

void CLI::print_version(std::ostream &out) {
	out << "Pesto version " << PESTO_VERSION_STRING << std::endl;
}

int CLI::start(int argc, char **argv) try {
	auto options = parse_options(argc, argv);

	if (options->debug()) {
		pesto::log::set_level(spdlog::level::debug);
		spdlog::set_level(spdlog::level::debug);
		logger_->debug("Debug mode enabled");
	} else if (options->quiet()) {
		pesto::log::set_level(spdlog::level::warn);
		spdlog::set_level(spdlog::level::warn);
	} else {
		pesto::log::set_level(spdlog::level::info);
	}
	logger_->info("Starting pesto-cli...");

	if (!options->is_valid()) {
		logger_->error("Invalid options");
		print_usage(std::cerr);
		return 1;
	}

	if (options->print_usage()) {
		print_usage(std::cerr);
		return 0;
	}

	if (options->print_version()) {
		print_version(std::cerr);
		return 0;
	}

	std::filesystem::path input_file = options->input_path();

	/* Frontend */
	logger_->info("Received input file '{}'", input_file.string().c_str());

	/* Check if input file is valid*/
	if (!std::filesystem::exists(input_file)) {
		logger_->error("Input file '{}' does not exist", input_file.string().c_str());
		return 1;
	}
	if (!std::filesystem::is_regular_file(input_file)) {
		logger_->error("Input file '{}' is not a regular file", input_file.string().c_str());
		return 1;
	}
	if (std::filesystem::exists(options->output_path()) &&
		std::filesystem::equivalent(input_file, options->output_path())) {
		throw std::invalid_argument("Input and output must be different files");
	}

	osl_scop_p scop = nullptr;
	if (options->read_scop()) {
		logger_->info("Considering input as openscop file");
		scop = parse_scop_file(input_file);
	} else {
		logger_->info("Considering input file as plain c");
		scop = parse_c_source_file(input_file);
	}

	if (scop == nullptr) {
		logger_->error("Failed to parse input file '{}'", input_file.string().c_str());
		return 1;
	}
	pesto::Bundle bundle(std::make_unique<pesto::ir::OpenScopIR>(scop));
	if (scop->next) {
		throw std::invalid_argument("Only one scop region per input file is supported");
	}
	if (!scop->statement) {
		throw std::invalid_argument("The scop region contains no statements to transform");
	}

	/* retrieve scop coordinates so we know where in the output file we should place the generated code */
	std::unique_ptr<osl_coordinates, decltype(&osl_coordinates_free)> coord_info(get_coordinates(scop),
																				 osl_coordinates_free);
	if (coord_info == nullptr) {
		logger_->warn("Scop does not contain coordinates, cannot run codegen");
	}
	/* Done frontend */

	/* Polyhedral magic will go here */

	/* add metadata that holds input and output paths */
	/* this can be useful for some passes like code generation */
	auto &file_info = bundle.metadata.get<pesto::metadata::FileInfo>();
	file_info.input = options->input_path();
	file_info.output = options->output_path();

	/* Build pass manager */
	std::unique_ptr<pesto::PassManager> pass_manager;

	/* if json config path is specified */
	if (options->config_path().has_value()) {
		logger_->info("Building pass manager from config file '{}'", options->config_path().value().c_str());

		std::unique_ptr<pesto::builder::PassManagerBuilder> builder =
			pesto::builder::PassManagerBuilder::create_default();

		pass_manager = builder->build(options->config_path().value());
		if (pass_manager == nullptr) {
			logger_->error("Error while building pass manager");
			return 1;
		}
	} else {
		logger_->info("No config file specified, using default pass pipeline");

		pass_manager = std::make_unique<pesto::PassManager>();

		// by default, do nothing. Just regegerate the input code. This is useful for testing the codegen pass.
		pass_manager->add_pass(std::make_unique<pass::CloogCodegenPass>());
	}

	logger_->info("Applying passes");
	bundle = pass_manager->run(std::move(bundle));

	if (!bundle.empty()) {
		logger_->warn("PassManager did not consume the bundle, did you forget to add a codegen pass at the end of your "
					  "pass pipeline ?");
		logger_->warn("Bundle output IR is {}", bundle.get_ir()->id().c_str());
	}

	auto bundle_output_file = get_bundle_output_source_file(bundle);
	if (!bundle_output_file.has_value()) {
		logger_->warn("No output source file generated by the bundle, no more work to do");
		logger_->info("Done");
		return 0;
	}

	logger_->info("Generated output file: {}", bundle_output_file.value().string().c_str());
	if (options->read_scop() || !coord_info) {
		throw std::runtime_error("Source code generation requires C input with scop coordinates");
	}

	/* list of files that must be cleaned up */
	std::set<std::filesystem::path> garbage_files;

	std::filesystem::path processing_file = bundle_output_file.value();
	garbage_files.insert(processing_file);

	auto &macro = bundle.metadata.get<pesto::metadata::Macro>();
	if (!macro.preprocessed_list.empty()) {
		std::filesystem::path pp_file_input =
			processing_file.parent_path() / (processing_file.stem().string() + ".in.c");
		logger_->info("Writing preprocessor input file '{}'", pp_file_input.string().c_str());
		write_preprocessor_input_file(bundle, pp_file_input);
		garbage_files.insert(pp_file_input);

		logger_->info("Running preprocessor on file '{}'", pp_file_input.string().c_str());
		std::filesystem::path pp_file_output =
			processing_file.parent_path() / (processing_file.stem().string() + ".pre");
		run_preprocessor(pp_file_input, pp_file_output);
		garbage_files.insert(pp_file_output);

		processing_file = pp_file_output;
	}

	/* Final work: sandwich generated code
		First copy input file until scop region
		Then append code generated by pesto
		Then copy rest of input file
	*/
	sandwich_code(options->input_path(), options->output_path(), processing_file, coord_info.get(), bundle);

	if (options->indent()) {
		logger_->info("Formatting generated code with '{}'", format_command_.c_str());
		run_formatter(options->output_path());
	}

	/* clean up */
	for (const auto &file : garbage_files) {
		if (std::filesystem::exists(file)) {
			logger_->debug("Removing file: {} ({})", file.string().c_str(), std::filesystem::remove(file));
		}
	}

	return 0;
} catch (const std::exception &e) {
	logger_->error("{}", e.what());
	return 1;
}

std::unique_ptr<pesto::Options> CLI::parse_options(int argc, char **argv) {
	return Options::build(argc, argv);
}

osl_scop_p CLI::parse_scop_file(const std::filesystem::path &input_file) {
	osl_scop_p scop = nullptr;
	FILE *in = fopen(input_file.c_str(), "r");
	if (in == nullptr) {
		logger_->error("Error while opening input file '{}'", input_file.string().c_str());
		return nullptr;
	}
	scop = osl_scop_read(in);

	fclose(in);
	return scop;
}

osl_scop_p CLI::parse_c_source_file(const std::filesystem::path &input_file) {
	osl_scop_p scop = nullptr;
	FILE *in = fopen(input_file.c_str(), "r");
	if (in == nullptr) {
		logger_->error("Error while opening input file '{}'", input_file.string().c_str());
		return nullptr;
	}

	logger_->info("Running clan on '{}'", input_file.string().c_str());

	clan_options_p clan_options = clan_options_malloc();
	clan_options->name = strdup(input_file.c_str());

	scop = clan_scop_extract(in, clan_options);
	clan_options_free(clan_options);
	fclose(in);
	if (scop == nullptr) {
		logger_->error("Clan scop extraction failed.");
		return nullptr;
	}

	return scop;
}

osl_coordinates_p CLI::get_coordinates(osl_scop_p &scop) {
	if (osl_generic_lookup(scop->extension, OSL_URI_COORDINATES) == nullptr) {
		return nullptr;
	}
	return osl_coordinates_clone((osl_coordinates_p)osl_generic_lookup(scop->extension, OSL_URI_COORDINATES));
}

std::optional<std::filesystem::path> CLI::get_bundle_output_source_file(const Bundle &bundle) {
	for (auto &byproduct : bundle.byproducts()) {
		auto &product = *byproduct;
		if (std::type_index(typeid(product)) == std::type_index(typeid(pesto::byproduct::OutputSourceFile))) {
			auto &source_product = dynamic_cast<pesto::byproduct::OutputSourceFile &>(product);
			return source_product.path();
		}
	}
	return std::nullopt;
}

void CLI::write_preprocessor_input_file(const pesto::Bundle &bundle, const std::filesystem::path &target) {
	std::ofstream out(target);
	if (!out.is_open()) {
		throw std::runtime_error("Could not open preprocessor input for writing: " + target.string());
	}

	/* write macros that must be preprocessed */
	/* ususally statements macros */
	auto &macro = bundle.metadata.get<pesto::metadata::Macro>();
	for (auto &macro_line : macro.preprocessed_list) {
		out << macro_line << std::endl;
	}

	/* write variable declarations */
	auto &var_decl = bundle.metadata.get<pesto::metadata::VarDecl>();
	out << "/* Variable declarations */" << std::endl;
	for (auto &var_id : var_decl.vars()) {
		out << var_decl.type_name << " " << var_id << ";" << std::endl;
	}

	/* copy rest of the bundle output file content */
	auto bundle_output_file = get_bundle_output_source_file(bundle);
	if (!bundle_output_file.has_value()) {
		throw std::runtime_error("No generated source to preprocess");
	}

	std::ifstream bundle_output(bundle_output_file.value());
	if (!bundle_output.is_open()) {
		throw std::runtime_error("Could not read generated source: " + bundle_output_file->string());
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

void CLI::run_preprocessor(const std::filesystem::path &input, const std::filesystem::path &output) {
	using namespace pesto::util;
	std::vector<std::string> cmd = {pp_command_, "-E", "-P", input.string()};
	auto result = Process{}
					  .command(cmd)
					  .stdout_to(process::RedirectTo::file(output.string()))
					  .stderr_to(process::RedirectTo::inherit())
					  .run();

	if (result.exit_code != 0) {
		logger_->error("Preprocessing failed: exit code {}", result.exit_code);
		logger_->error("Command: {}", fmt::join(cmd, " "));
		throw std::runtime_error("Generated code preprocessing failed");
	}
}

void CLI::sandwich_code(const std::filesystem::path &input, const std::filesystem::path &output,
						const std::filesystem::path &generated_code, osl_coordinates_p coord, const Bundle &bundle) {
	if (!coord || coord->line_start < 1 || coord->line_end < coord->line_start || coord->indent < 0) {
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
		if (std::type_index(typeid(product)) == std::type_index(typeid(pesto::byproduct::HeaderFile))) {
			auto &header_product = dynamic_cast<pesto::byproduct::HeaderFile &>(product);
			output_file << "#include \"" << header_product.path().filename().string() << "\"" << std::endl;
		}
	}

	/* write macros that are not preprocessed */
	auto &macro = bundle.metadata.get<pesto::metadata::Macro>();
	for (auto &macro_line : macro.non_processed_list) {
		output_file << macro_line << std::endl;
	}

	/* copy original file, replacing the scop section with the generated code.
	   clan's coordinates are asymmetric: line_start is the line after `#pragma scop`,
	   line_end is the `#pragma endscop` line itself. The scop pragma line is dropped
	   only when it really is one, so unexpected coordinates never eat a source line. */
	static const std::regex kScopPragma(R"(^\s*#\s*pragma\s+scop\b.*)");
	const long int pragma_line = coord->line_start - 1;
	std::string line;
	long int current_line = 1;
	while (std::getline(input_file, line)) {
		if (current_line == pragma_line && std::regex_match(line, kScopPragma)) {
			current_line++;
			continue;
		}
		if (current_line == coord->line_start) {
			// Generated iterators must not redeclare variables in the surrounding function.
			output_file << std::string(coord->indent, ' ') << "{" << std::endl;
			std::string gen_line;
			while (std::getline(generated_file, gen_line)) {
				output_file << std::string(coord->indent + 4, ' ') << gen_line << std::endl;
			}
			output_file << std::string(coord->indent, ' ') << "}" << std::endl;
		}
		if (current_line > coord->line_end || current_line < coord->line_start) {
			output_file << line << std::endl;
		}
		current_line++;
	}

	if (input_file.bad() || generated_file.bad() || current_line <= coord->line_end) {
		throw std::runtime_error("Could not assemble output from the scop source coordinates");
	}
	output_file.close();
	std::filesystem::rename(staged_output, output);
}

void CLI::run_formatter(const std::filesystem::path &target) {
	using namespace pesto::util;
	std::vector<std::string> cmd = {format_command_, "-i", target.string()};
	process::Result result =
		Process{}.command(cmd).stdout_to(process::RedirectTo::null()).stderr_to(process::RedirectTo::null()).run();

	logger_->debug("Running formatter command: {}", fmt::join(cmd, " "));

	if (result.exit_code != 0) {
		logger_->warn("Code formatting failed: exit code {}", result.exit_code);
		logger_->warn("Command: {}", fmt::join(cmd, " "));
	}
}
