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

class NameHelper {
  public:
	NameHelper(int depth, std::string outerForIt, std::string innerForIt);
	virtual ~NameHelper();

	void setSeparator(std::string sep);
	void setPrefix(std::string prefix);
	std::string getPrefixStr();

	std::string &getSeparator();
	std::string &getPrefix();

	std::string outerForLBName();
	std::string outerForUBName();
	std::string innerForLBName();
	std::string innerForUBName();
	std::string divName();
	std::string targetVolName();
	std::string pcMaxName();
	std::string ehrhartFnName();
	std::string ehrhartMaxFnName();
	std::string trahrheFnName();
	std::string trahrheIteratorName();
	std::string tileArrayName();
	std::string scheduleName();

	std::string innerForIteratorName();

  private:
	int depth;
	std::string sep_;
	std::string prefix_;
	std::string outerForIt_;
	std::string innerForIt_;
};

enum class StmtType {
	HEAD,
	BODY,
};

class ParamTilingCodegen {
  public:
	ParamTilingCodegen(StmtGroup &group, TilingData &data, int nestId, __isl_take isl_set *innerDomain);
	~ParamTilingCodegen();

	void genStmt(std::ostream &os, StmtType type);

	void setEndline(std::string endline);

	void setTilingType(pass::ParamTilingType type);
	void setBoundComputeMethod(pass::BoundComputeMethod method);
	void setBoundCorrectionStrategy(pass::BoundCorrectionStrategy strategy);
	void setVolumeCheckStrategy(pass::VolumeCheckStrategy strategy);
	void setVolumeCheckThreshold(std::string threshold);

	void genScheduleHeaderFile(std::ostream &os);

  private:
	std::shared_ptr<spdlog::logger> logger;

	StmtGroup &group;
	TilingData &data;
	pass::ParamTilingType tilingType;
	struct clast_for &outerFor;
	std::size_t tilingDepth;
	isl_set *innerDomain;

	pass::BoundComputeMethod boundComputeMethod;
	std::string endline;
	pass::BoundCorrectionStrategy boundCorrectionStrategy;
	pass::VolumeCheckStrategy volumeCheckStrategy;
	std::string volumeCheckThreshold;

	NameHelper &nameHelper;
	NameHelper &trahrheNameHelper;

	/** Tiling data (owned or borrowed) enclosing this group at the given depth, or nullptr. */
	TilingData *findTilingDataAtDepth(std::size_t depth) const;

	void genStmtRectangular(std::ostream &os, StmtType type);
	void genStmtAlgebraic(std::ostream &os, StmtType type);
	void genStmtScheduled(std::ostream &os, StmtType type);

	void genHeaderStmtAlgebraic(std::ostream &os);
	void genBodyStmtAlgebraic(std::ostream &os);

	void genHeaderStmtRectangular(std::ostream &os);
	void genBodyStmtRectangular(std::ostream &os);

	void genHeaderStmtScheduled(std::ostream &os);
	void genBodyStmtScheduled(std::ostream &os);
};
} // namespace pesto::ptile
