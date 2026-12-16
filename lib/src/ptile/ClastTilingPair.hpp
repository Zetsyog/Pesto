/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <string>
#include <utility>
#include <vector>

#include <cloog/cloog.h>

namespace pesto::ptile {

class ClastTilingPair {
  public:
	unsigned int depth; // tiling depth

	bool is_under_gap = false; // tile loop placed inside t2 instead of at the top

	struct clast_for *inner_for;
	struct clast_for *outer_for;

	std::vector<struct clast_for *> outer_fors;		   // une enveloppe par nid
	std::vector<clast_user_stmt *> outer_header_stmts; // lbzt3/ubzt3, avant chaque enveloppe
	std::vector<clast_user_stmt *> outer_body_stmts;   // lbt3/ubt3, dans chaque enveloppe

	struct clast_user_stmt *outer_header_stmt = nullptr;
	struct clast_user_stmt *outer_body_stmt = nullptr;
	std::vector<struct clast_user_stmt *> inner_body_stmts0;
	std::vector<struct clast_user_stmt *> inner_body_stmts1;
	struct clast_user_stmt *inner_body_stmt0 = nullptr; // == innerBodyStmts0[0], kept for the null checks
	struct clast_user_stmt *inner_body_stmt1 = nullptr;
	// Bornes de la boucle de reduction, une paire (LB, UB) par nid, capturees
	// en texte avant toute reecriture des bornes par insertInnerLoopBounds.
	std::vector<std::pair<std::string, std::string>> red_bounds;
};

} // namespace pesto::ptile
