/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

/*
 * Not stable: these helpers are the internals of pesto's tiling passes. They are installed for
 * passes written outside pesto, but may change or go in any release (doc/stability.md).
 */

#include <cloog/cloog.h>
#include <isl/set.h>
#include <osl/osl.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Insert a statement after another following the depth first traversal of the
 * syntax tree
 * @return inserted statement
 */
struct clast_stmt *pesto_clast_insert_indepth(struct clast_stmt *before, struct clast_stmt *stmt);

/**
 * Insert a statement after another, they will be at the same level
 * @return inserted statement
 */
struct clast_stmt *pesto_clast_insert_after(struct clast_stmt *before, struct clast_stmt *stmt);

/**
 * Insert a statement before another, they will be at the same level
 * @return inserted statement
 */
struct clast_stmt *pesto_clast_insert_before(struct clast_stmt *root, struct clast_stmt *before,
											 struct clast_stmt *stmt);

/**
 * Return a pointer to the next statement deeper in the syntax tree
 * according to the depth first traversal
 * @param stmt the branch statement
 * @return NULL if there is no deeper statement
 */
struct clast_stmt *pesto_clast_branch_deeper_next(struct clast_stmt *stmt);

/*
  Return the next statement according to the depth first traversal of the
	syntax tree
*/
struct clast_stmt *pesto_clast_get_next(struct clast_stmt *stmt);

int pesto_clast_stmt_is_branch(struct clast_stmt *stmt);

struct clast_stmt *pesto_clast_get_stmt_before(struct clast_stmt *root, struct clast_stmt *stmt);

/**
 * Return a pointer to next statement according to the depth first traversal of
 * the syntax tree
 */
struct clast_stmt **pesto_clast_get_next_ptr(struct clast_stmt *stmt);

struct clast_user_stmt *pesto_clast_create_stmt(CloogOptions *cloog_options, CloogDomain *domain, unsigned int id);

/**
 * For a given clast, traverse the syntax tree and return all the user
 * statements
 * @param root the root of the syntax tree
 * @param size the number of user statements
 */
struct clast_user_stmt **pesto_clast_get_user_stmt_list(struct clast_stmt *root, int *size);

/**
 * Return the parent loop of a given statement
 * @param root the root of the syntax tree
 * @param stmt the statement
 * @return the parent loop or NULL if the statement is not in a loop
 */
struct clast_for *pesto_clast_get_parent_clast_for(struct clast_stmt *root, struct clast_stmt *stmt);

/**
 * Check if a given for loop is a child of another for loop
 * @param root the root of the syntax tree
 * @param parent the potential parent loop
 * @param child the potential child loop
 * @return true if parent is a parent of child, false otherwise
 */
int pesto_clast_is_parent_clast_for(struct clast_stmt *root, struct clast_for *parent, struct clast_for *child);

/**
 * Compute the depth of a given clast_for inside the syntax tree
 * Depth is the number of for loops that are the parent of the given for loop
 * @param root the root of the syntax tree
 * @param for_stmt the for statement
 */
int pesto_clast_for_depth(struct clast_stmt *root, struct clast_for *for_stmt);

/**
 * Compute the original bound (upper or lower) of a given clast_for
 * By original, it means the bound before any tiling transformation
 * @param for_stmt the for statement
 * @param bound the bound to get (0 for lower, 1 for upper)
 * @return the computed bound
 */
struct clast_expr *pesto_clast_for_compute_original_bound(CloogNames *names, struct clast_for *inner_for,
														  struct clast_for *outer_for, int bound);

/**
 * Create a hard copy of a CloogNames structure
 */
CloogNames *pesto_cloog_names_hard_copy(CloogNames *names);

/**
 * add tags clast loops according to information in scop's osl_loop extension
 * Stolen from cloog source
 */
int pesto_clast_annotate_loops(osl_scop_p program, struct clast_stmt *root);

/**
 * TODO: document
 */
struct clast_expr *pesto_clast_bound_from_isl_set(CloogNames *names, __isl_keep isl_set *set, int bound, int dim);

/**
 * @brief search for the corresponding outer tiling for of the given clast for
 * This function will search among all the clast for that contains @param inner_for
 * and return the one that iterate over the tile space of @param inner_for
 * @param root the root of the clast tree
 * @param inner_for the inner for to search for
 * @return struct clast_for* the outer for that contains the inner for
 * @note the function will return NULL if no outer for is found
 */
struct clast_for *pesto_clast_find_outer_tiling_for(struct clast_stmt *root, struct clast_for *inner_for);

/**
 * @brief search for the outermost tiling for of the given statement
 * This function will search among all the clast for that contains @param stmt
 * and return the one that is the outermost and iterating over a tile space
 * @param root the root of the clast tree
 * @param stmt the statement to search for
 * @return struct clast_for* the outermost for that contains the statement and iterates over a tile space
 * @note the function will return NULL if no outer for is found
 */
struct clast_for *pesto_clast_get_outermost_tiling_for(struct clast_stmt *root, struct clast_stmt *stmt);

/**
 * @brief insert a clast_for that encloses the given statement
 * @param root the root of the clast tree
 * @param stmt the statement to enclose
 * @return the inserted clast_for
 */
struct clast_for *pesto_clast_insert_enclosing_for(struct clast_stmt *root, struct clast_stmt *stmt,
												   CloogDomain *domain);

/**
 * @brief return the innermost clast_for in a given block
 * @param root_for the outermost for loop
 * @return the innermost clast_for in the given block
 */
struct clast_for *pesto_clast_get_innermost_for(struct clast_stmt *root_for);

struct clast_stmt *pesto_clast_stmt_hard_copy(struct clast_stmt *stmt);

/**
 * @brief develop  the given fraction expression into a sum of terms
 * Take as input a fraction expression of the form (a1*X1 + a2*X2 + ... + an*Xn)/d
 * and return a clast_reduction expression of the form a1*X1/d + a2*X2/d + ... + an*Xn/d
 * @param bin the fraction expression to develop
 * @return the developed expression as a clast_reduction
 */
struct clast_expr *pesto_clast_develop_fraction(struct clast_binary *bin);

/**
 * @brief Develop clast substitutions for array accesses
 * The generated code with the applied schedule can lead to complex array accesses
 * like A[(-i+2*j-1)/2]
 * Compilers like gcc do not like such accesses and they can lead to inefficient code
 * This function will replace such accesses where all terms are developped
 * like A[-i/2+j-1/2]
 * compiler seems to like that better
 * @param user_stmt
 */
void pesto_clast_user_stmt_develop_substitutions(struct clast_user_stmt *user_stmt);

/**
 * @brief Develop clast substitutions for array accesses for all user statements in the syntax tree
 * This function will call clast_root_develop_substitutions for each user statement in the syntax tree
 * @param root
 */
void pesto_clast_root_develop_user_stmt_substitutions(struct clast_root *root);

#ifdef __cplusplus
}
#endif
