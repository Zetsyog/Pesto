/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include "pipeline/TpzTilingPB.hpp"
#include "pipeline/GenClastPB.hpp"
#include "pipeline/PassManagerBuilder.hpp"
#include <pesto/pass/TpzTilingPass.hpp>

#include <stdexcept>

using namespace pesto::pipeline;

TpzTilingPB::TpzTilingPB() {
	logger_ = log::get_logger("pb/tpz-tiling");
}

TpzTilingPB::~TpzTilingPB() {}

std::unique_ptr<pesto::pass::IPass> TpzTilingPB::build(PassManagerBuilder &builder, const Json &j) {
	using pesto::pass::TpzTilingPass;

	TpzTilingPass::Options options;

	for (auto &[key, val] : j.items()) {
		// ignore uuid
		if (key == "uuid") {
			continue;
		} else if (key == "useMinVolume") {
			options.should_use_min_volume = get_bool(get_id(), key, val);
		} else if (key == "reductionTileAboveGap") {
			options.should_tile_reduction_above_gap = get_bool(get_id(), key, val);
		} else if (key == "tileReduction") {
			options.should_tile_reduction = get_bool(get_id(), key, val);
		} else if (key == "reductionExtent") {
			const std::string v = get_enum(get_id(), key, val, {"tight", "auto", "wide"});
			if (v == "tight") {
				options.reduction_extent = TpzTilingPass::ReductionExtent::kTight;
			} else if (v == "auto") {
				options.reduction_extent = TpzTilingPass::ReductionExtent::kAuto;
			} else {
				options.reduction_extent = TpzTilingPass::ReductionExtent::kWide;
			}
		} else if (key == "maxcut") {
			const std::string v = get_enum(get_id(), key, val, {"script", "trahrhe"});
			options.maxcut_source =
				v == "trahrhe" ? TpzTilingPass::MaxcutSource::kTrahrhe : TpzTilingPass::MaxcutSource::kScript;
		} else if (key == "clast") {
			if (!val.is_object()) {
				config_error(get_id(), "option 'clast' must be a JSON object");
			}
			auto clast_pb = builder.get_pass_builder(GenClastPB::get_id());
			if (!clast_pb.has_value()) {
				logger_->error("'{}' pass builder not found. 'clast' attribute requires it.", GenClastPB::get_id());
				throw std::runtime_error("'" + GenClastPB::get_id() + "' pass builder not found");
			}
			// Apply on the preset options so defaults not given in 'clast' are kept.
			static_cast<GenClastPB &>(clast_pb->get()).configure(options.gen_clast, val);
		} else {
			check_keys(
				get_id(), j,
				{"useMinVolume", "reductionTileAboveGap", "tileReduction", "reductionExtent", "maxcut", "clast"});
		}
	}

	try {
		return std::make_unique<TpzTilingPass>(std::move(options));
	} catch (const std::invalid_argument &e) {
		config_error(get_id(), e.what());
	}
}
