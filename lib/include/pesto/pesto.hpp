/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

// Every public header of libpesto that this build installs (see pesto/config.hpp).

#pragma once

#include <pesto/config.hpp>
#include <pesto/version.hpp>

// Core
#include <pesto/Bundle.hpp>
#include <pesto/ByProduct.hpp>
#include <pesto/MetadataContainer.hpp>
#include <pesto/ParamConstraint.hpp>
#include <pesto/PassManager.hpp>
#if PESTO_HAS_PLUTO
#include <pesto/PlutoWrapper.hpp>
#endif
#include <pesto/log/logging.hpp>
#include <pesto/source.hpp>
#include <pesto/util/TemporaryDirectory.hpp>

// Metadata
#include <pesto/metadata/FileInfo.hpp>
#include <pesto/metadata/Macro.hpp>
#include <pesto/metadata/SourceRegion.hpp>
#include <pesto/metadata/VarDecl.hpp>

// By-products
#include <pesto/byproduct/HeaderFile.hpp>
#include <pesto/byproduct/OutputSourceFile.hpp>
#include <pesto/byproduct/SideSourceFile.hpp>

// IRs
#if PESTO_HAS_CLOOG
#include <pesto/ir/ClastIR.hpp>
#endif
#include <pesto/ir/IR.hpp>
#include <pesto/ir/IslIR.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/ir/OslIsl.hpp>

// Passes
#if PESTO_HAS_PASS_CLOOG_CODEGEN
#include <pesto/pass/CloogCodegenPass.hpp>
#endif
#if PESTO_HAS_PASS_CUSTOM_VEC_PRAGMA
#include <pesto/pass/CustomVecPragmaPass.hpp>
#endif
#if PESTO_HAS_PASS_DUMP_OSL
#include <pesto/pass/DumpOslPass.hpp>
#endif
#if PESTO_HAS_PASS_GEN_CLAST
#include <pesto/pass/GenClastPass.hpp>
#endif
#if PESTO_HAS_PASS_MATCH_CRITERIA
#include <pesto/pass/MatchCriteriaPass.hpp>
#endif
#if PESTO_HAS_PASS_PARAM_CONTEXT
#include <pesto/pass/ParamContextPass.hpp>
#endif
#if PESTO_HAS_PASS_PARAM_TILING
#include <pesto/pass/ParamTilingPass.hpp>
#endif
#include <pesto/pass/Pass.hpp>
#if PESTO_HAS_PASS_PLUTO
#include <pesto/pass/PlutoPass.hpp>
#endif
#if PESTO_HAS_PASS_SKEW
#include <pesto/pass/SkewPass.hpp>
#include <pesto/pass/SkewTransform.hpp>
#endif
#if PESTO_HAS_PASS_TO_ISL
#include <pesto/pass/ToIslPass.hpp>
#endif
#if PESTO_HAS_PASS_TO_OPENSCOP
#include <pesto/pass/ToOpenScopPass.hpp>
#endif
#if PESTO_HAS_PASS_TPZ_TILING
#include <pesto/pass/TpzTilingPass.hpp>
#endif

// Pipelines
#include <pesto/pipeline/load.hpp>
