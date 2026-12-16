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

	bool underGap = false; // tile loop placed inside t2 instead of at the top

	struct clast_for *innerFor;
	struct clast_for *outerFor;

	std::vector<struct clast_for *> outerFors;		 // une enveloppe par nid
	std::vector<clast_user_stmt *> outerHeaderStmts; // lbzt3/ubzt3, avant chaque enveloppe
	std::vector<clast_user_stmt *> outerBodyStmts;	 // lbt3/ubt3, dans chaque enveloppe

	struct clast_user_stmt *outerHeaderStmt = nullptr;
	struct clast_user_stmt *outerBodyStmt = nullptr;
	std::vector<struct clast_user_stmt *> innerBodyStmts0;
	std::vector<struct clast_user_stmt *> innerBodyStmts1;
	struct clast_user_stmt *innerBodyStmt0 = nullptr; // == innerBodyStmts0[0], kept for the null checks
	struct clast_user_stmt *innerBodyStmt1 = nullptr;
	// Bornes de la boucle de reduction, une paire (LB, UB) par nid, capturees
	// en texte avant toute reecriture des bornes par insertInnerLoopBounds.
	std::vector<std::pair<std::string, std::string>> redBounds;
};

} // namespace pesto::ptile
