/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <osl/osl.h>

#include "Options.hpp"
#include <pesto/pesto.hpp>

namespace pesto {

class CLI {

  public:
	CLI();

	int start(int argc, char **argv);

	void print_usage(std::ostream &out);
	void print_version(std::ostream &out);

  private:
	std::string pp_command_;
	std::string format_command_;
	std::shared_ptr<spdlog::logger> logger_;

	/**
	 * @brief Parse command line options.
	 * @param argc Number of command line arguments.
	 * @param argv Command line arguments.
	 * @return Unique pointer to parsed options.
	 */
	std::unique_ptr<Options> parse_options(int argc, char **argv);

	/* FRONTEND */
	/**
	 * @brief Parse an openscop file.
	 * @param inputPath Path to the input file.
	 * @return Unique pointer to the parsed scop.
	 */
	osl_scop_p parse_scop_file(const std::filesystem::path &input_path);
	/**
	 * @brief Parse a C source file.
	 * Uses clan to extract the scop from the source file.
	 * @param inputPath Path to the input file.
	 * @return Unique pointer to the parsed scop.
	 */
	osl_scop_p parse_c_source_file(const std::filesystem::path &input_path);

	/**
	 * @brief Get the coordinates from a scop.
	 * Coordinates holds information about where the scop pragmas were located in the original source file, which is
	 * useful to know where to place the generated code.
	 * @param scop The scop to extract coordinates from.
	 * @return Unique pointer to the coordinates.
	 */
	osl_coordinates_p get_coordinates(osl_scop_p &scop);
	/* END FRONTEND */

	std::optional<std::filesystem::path> get_bundle_output_source_file(const Bundle &bundle);

	/**
	 * @brief Write the preprocessor input file.
	 * This file contains the generated code from the codegen pass, as well as any necessary includes and macros. This
	 * file destined to be passed to the preprocessor
	 * @param bundle The bundle containing the code to preprocess.
	 * @param target The path to the target file.
	 */
	void write_preprocessor_input_file(const pesto::Bundle &bundle, const std::filesystem::path &target);

	/**
	 * @brief Run the preprocessor on a file.
	 * @param inputFile The path to the input file.
	 * @param outputFile The path to the output file.
	 */
	void run_preprocessor(const std::filesystem::path &input_file, const std::filesystem::path &output_file);
	/**
	 * @brief Sandwich the generated code between two parts of the original file.
	 * This is done by copying the original file until reaching the scop section, then inserting the pesto generated
	 * code, and finally copying the rest of the original file. This allows to preserve any code outside of the scop, as
	 * well as any formatting and comments in the original file. The generated code is expected to be preprocessed, so
	 * that it can be directly inserted in the original file without any further processing. The generated code is
	 * expected to be located in a separate file, which is passed as an argument to this function, so that it can be
	 * read and inserted in the original file. The coordinates of the scop are also passed as an argument, so that we
	 * know where in the original file we should insert the generated code.
	 * @param original The path to the original file.
	 * @param dest The path to the destination file.
	 * @param generatedCodeFile The path to the generated code file.
	 * @param coord The coordinates of the scop.
	 * @param bundle The bundle containing the code to generate.
	 */
	void sandwich_code(const std::filesystem::path &original, const std::filesystem::path &dest,
					   const std::filesystem::path &generated_code_file, osl_coordinates_p coord, const Bundle &bundle);

	/**
	 * @brief Run the code formatter on a file.
	 * @param targetFile The path to the target file.
	 */
	void run_formatter(const std::filesystem::path &target_file);
};

} // namespace pesto