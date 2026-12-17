/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#pragma once

#include <any>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <typeinfo>
#include <unordered_map>
#include <utility>

namespace pesto {

/**
 * Values of any type, at most one per type: the metadata of a Bundle (`bundle.metadata`), through
 * which passes hand information to the passes after them.
 */
class MetadataContainer {
  public:
	/** The stored T, default-constructed and stored first when there is none. */
	template <typename T> T &get() {
		const std::type_index key{typeid(T)};
		auto it = store_.find(key);
		if (it == store_.end()) {
			auto [inserted_it, _] = store_.emplace(key, T{});
			return std::any_cast<T &>(inserted_it->second);
		}
		return std::any_cast<T &>(it->second);
	}

	/** The stored T. Throws std::out_of_range when there is none. */
	template <typename T> const T &get() const {
		const T *value = find<T>();
		if (value == nullptr) {
			throw std::out_of_range{std::string{"MetadataContainer: type not found: "} + typeid(T).name()};
		}
		return *value;
	}

	/** The stored T, or null when there is none. Never stores anything. */
	template <typename T> T *find() {
		auto it = store_.find(std::type_index{typeid(T)});
		return it == store_.end() ? nullptr : std::any_cast<T>(&it->second);
	}
	template <typename T> const T *find() const {
		auto it = store_.find(std::type_index{typeid(T)});
		return it == store_.end() ? nullptr : std::any_cast<T>(&it->second);
	}

	/** Stores `value`, replacing the T stored before, if any. */
	template <typename T> void set(T value) {
		store_.insert_or_assign(std::type_index{typeid(T)}, std::move(value));
	}

	/** Whether a T is stored. */
	template <typename T> bool has() const {
		return store_.count(std::type_index{typeid(T)}) > 0;
	}

	/** Removes the stored T. Returns whether there was one. */
	template <typename T> bool erase() {
		return store_.erase(std::type_index{typeid(T)}) > 0;
	}

	/** Removes every value. */
	void clear() {
		store_.clear();
	}
	/** The number of stored values. */
	std::size_t size() const {
		return store_.size();
	}

  private:
	std::unordered_map<std::type_index, std::any> store_;
};

} // namespace pesto
