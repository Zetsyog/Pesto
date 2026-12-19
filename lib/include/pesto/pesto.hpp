/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

// Every public header of libpesto.

#pragma once

#include <pesto/version.hpp>

// Core
#include <pesto/Bundle.hpp>
#include <pesto/ByProduct.hpp>
#include <pesto/MetadataContainer.hpp>
#include <pesto/ParamConstraint.hpp>
#include <pesto/PassManager.hpp>
#include <pesto/PlutoWrapper.hpp>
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
#include <pesto/ir/ClastIR.hpp>
#include <pesto/ir/IR.hpp>
#include <pesto/ir/IslIR.hpp>
#include <pesto/ir/OpenScopIR.hpp>
#include <pesto/ir/OslIsl.hpp>

// Passes
#include <pesto/pass/CloogCodegenPass.hpp>
#include <pesto/pass/CustomVecPragmaPass.hpp>
#include <pesto/pass/DumpOslPass.hpp>
#include <pesto/pass/GenClastPass.hpp>
#include <pesto/pass/MatchCriteriaPass.hpp>
#include <pesto/pass/ParamContextPass.hpp>
#include <pesto/pass/ParamTilingPass.hpp>
#include <pesto/pass/Pass.hpp>
#include <pesto/pass/PlutoPass.hpp>
#include <pesto/pass/SkewPass.hpp>
#include <pesto/pass/SkewTransform.hpp>
#include <pesto/pass/ToIslPass.hpp>
#include <pesto/pass/ToOpenScopPass.hpp>
#include <pesto/pass/TpzTilingPass.hpp>

// Pipelines
#include <pesto/pipeline/load.hpp>
