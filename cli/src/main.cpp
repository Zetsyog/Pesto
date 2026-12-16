/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "CLI.hpp"

int main(int argc, char **argv) {
	pesto::CLI cli;

	int exit_code = cli.start(argc, argv);

	return exit_code;
}
