/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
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

	/** The current IR as a T, or null when the bundle holds another IR (or none). */
	template <class T> T *ir_as() {
		return ir_ && ir_->id() == T::kId ? static_cast<T *>(ir_.get()) : nullptr;
	}
	template <class T> const T *ir_as() const {
		return ir_ && ir_->id() == T::kId ? static_cast<const T *>(ir_.get()) : nullptr;
	}

	/** The current IR as a T. Throws std::runtime_error when the bundle holds another IR. */
	template <class T> T &ir() {
		return *checked<T>(ir_as<T>());
	}
	template <class T> const T &ir() const {
		return *checked<T>(ir_as<T>());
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
	template <class T> std::vector<const T *> byproducts_of() const {
		std::vector<const T *> found;
		for (const auto &byproduct : byproducts_) {
			if (const auto *typed = dynamic_cast<const T *>(byproduct.get())) {
				found.push_back(typed);
			}
		}
		return found;
	}

  private:
	template <class T, class P> P *checked(P *ir) const {
		if (!ir) {
			throw std::runtime_error("Bundle: expected IR '" + std::string(T::kId) + "', got '" + std::string(ir_id()) +
									 "'");
		}
		return ir;
	}

	std::unique_ptr<IR> ir_;
	std::vector<std::unique_ptr<IByProduct>> byproducts_;
};

} // namespace pesto
