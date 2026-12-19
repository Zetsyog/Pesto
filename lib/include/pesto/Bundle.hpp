/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <concepts>
#include <format>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <pesto/ByProduct.hpp>
#include <pesto/MetadataContainer.hpp>
#include <pesto/ir/IR.hpp>

namespace pesto {

/**
 * The program as it goes through the passes: one IR, metadata that passes use to talk to each
 * other, and by-products (the files the passes write). Move-only.
 */
class Bundle {
	using IR = ir::IR;

  public:
	/** The id of an empty bundle's IR. */
	static constexpr std::string_view kEmptyId = "empty";

	/** Arbitrary typed values, one per type: metadata.get<T>(), set<T>(), has<T>(). */
	MetadataContainer metadata;

	Bundle() = default;
	explicit Bundle(std::unique_ptr<IR> ir) : ir_(std::move(ir)) {}

	Bundle(const Bundle &) = delete;
	Bundle &operator=(const Bundle &) = delete;

	Bundle(Bundle &&) = default;
	Bundle &operator=(Bundle &&) = default;

	bool empty() const {
		return !ir_;
	}
	/** The id of the current IR, or kEmptyId. */
	std::string_view ir_id() const {
		return ir_ ? ir_->id() : kEmptyId;
	}

	/** The current IR, or null. */
	const IR *ir() const {
		return ir_.get();
	}
	IR *ir() {
		return ir_.get();
	}

	/**
	 * The current IR as a T, or null when the bundle holds another IR (or none). Const on a const
	 * bundle.
	 */
	template <ir::ConcreteIR T, class Self> auto *ir_as(this Self &&self) {
		using Target = std::conditional_t<std::is_const_v<std::remove_reference_t<Self>>, const T, T>;
		return self.ir_ && self.ir_->id() == T::kId ? static_cast<Target *>(self.ir_.get()) : nullptr;
	}

	/**
	 * The current IR as a T. Const on a const bundle. Throws std::runtime_error when the bundle holds
	 * another IR.
	 */
	template <ir::ConcreteIR T, class Self> auto &ir(this Self &&self) {
		auto *ir = self.template ir_as<T>();
		if (!ir) {
			throw std::runtime_error(std::format("Bundle: expected IR '{}', got '{}'", T::kId, self.ir_id()));
		}
		return *ir;
	}

	/** Replaces the IR; null empties the bundle. */
	void set_ir(std::unique_ptr<IR> ir) {
		ir_ = std::move(ir);
	}

	void add_byproduct(std::unique_ptr<IByProduct> byproduct) {
		byproducts_.push_back(std::move(byproduct));
	}
	const std::vector<std::unique_ptr<IByProduct>> &byproducts() const {
		return byproducts_;
	}
	/** The by-products that are a T (or derive from it), in the order they were added. */
	template <std::derived_from<IByProduct> T> std::vector<const T *> byproducts_of() const {
		std::vector<const T *> found;
		for (const auto &byproduct : byproducts_) {
			if (const auto *typed = dynamic_cast<const T *>(byproduct.get())) {
				found.push_back(typed);
			}
		}
		return found;
	}

  private:
	std::unique_ptr<IR> ir_;
	std::vector<std::unique_ptr<IByProduct>> byproducts_;
};

} // namespace pesto
