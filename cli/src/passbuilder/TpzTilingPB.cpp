/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/pass/TpzTiling.hpp>
#include <pesto/passbuilder/GenClastPB.hpp>
#include <pesto/passbuilder/TpzTilingPB.hpp>

using namespace pesto::builder;

TpzTilingPB::TpzTilingPB() {
	logger = log::get_logger("pb/tpz-tiling");
}

TpzTilingPB::~TpzTilingPB() {}

std::unique_ptr<pesto::pass::IPass> TpzTilingPB::build(PassManagerBuilder &builder, const json &j) {
	using pesto::pass::TpzTilingPass;

	std::unique_ptr<TpzTilingPass> pass = std::make_unique<TpzTilingPass>();

	for (auto &[key, val] : j.items()) {
		// ignore uuid
		if (key == "uuid") {
			continue;
		} else if (key == "useMinVolume") {
			pass->setUseMinVolume(getBool(getID(), key, val));
		} else if (key == "reductionTileAboveGap") {
			pass->setReductionAboveGap(getBool(getID(), key, val));
		} else if (key == "tileReduction") {
			pass->setTileReduction(getBool(getID(), key, val));
		} else if (key == "reductionExtent") {
			const std::string v = getEnum(getID(), key, val, {"tight", "auto", "wide"});
			if (v == "tight") {
				pass->setReductionExtent(TpzTilingPass::ReductionExtent::Tight);
			} else if (v == "auto") {
				pass->setReductionExtent(TpzTilingPass::ReductionExtent::Auto);
			} else {
				pass->setReductionExtent(TpzTilingPass::ReductionExtent::Wide);
			}
		} else if (key == "maxcut") {
			const std::string v = getEnum(getID(), key, val, {"script", "trahrhe"});
			pass->setMaxcutSource(v == "trahrhe" ? TpzTilingPass::MaxcutSource::Trahrhe
												 : TpzTilingPass::MaxcutSource::Script);
		} else if (key == "clast") {
			if (!val.is_object()) {
				configError(getID(), "option 'clast' must be a JSON object");
			}
			auto clastPB = builder.getPassBuilder(GenClastPB::getID());
			if (!clastPB.has_value()) {
				logger->error("'{}' pass builder not found. 'clast' attribute requires it.", GenClastPB::getID());
				throw std::runtime_error("'" + GenClastPB::getID() + "' pass builder not found");
			}
			// Apply on the preset pass so defaults not given in 'clast' are kept.
			static_cast<GenClastPB &>(clastPB->get()).configure(pass->getGenClastPass(), val);
		} else {
			checkKeys(getID(), j,
					  {"useMinVolume", "reductionTileAboveGap", "tileReduction", "reductionExtent", "maxcut", "clast"});
		}
	}

	return pass;
}
