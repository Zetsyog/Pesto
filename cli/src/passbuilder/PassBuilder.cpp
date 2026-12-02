/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <stdexcept>

#include <pesto/PassBuilder.hpp>

using namespace pesto::builder;

IPassBuilder::IPassBuilder() {
	logger = log::get_logger("pass-builder");
}
IPassBuilder::~IPassBuilder() {}

void IPassBuilder::configError(const std::string &uuid, const std::string &msg) const {
	// Not logged here: the CLI logs the exception once.
	throw std::invalid_argument("pass '" + uuid + "': " + msg);
}

static std::string joinQuoted(std::initializer_list<const char *> names) {
	std::string out;
	for (const char *n : names) {
		out += (out.empty() ? "'" : ", '") + std::string(n) + "'";
	}
	return out;
}

void IPassBuilder::checkKeys(const std::string &uuid, const json &j, std::initializer_list<const char *> known) const {
	if (!j.is_object()) {
		configError(uuid, "the pass configuration must be a JSON object");
	}
	for (auto &[key, val] : j.items()) {
		(void)val;
		if (key == "uuid") {
			continue;
		}
		bool ok = false;
		for (const char *k : known) {
			ok = ok || key == k;
		}
		if (!ok) {
			configError(uuid, "unknown option '" + key + "'" +
								  (known.size() ? " (expected one of " + joinQuoted(known) + ")" : " (it takes none)"));
		}
	}
}

bool IPassBuilder::getBool(const std::string &uuid, const std::string &key, const json &val) const {
	if (!val.is_boolean()) {
		configError(uuid, "option '" + key + "' must be a boolean");
	}
	return val.get<bool>();
}

int IPassBuilder::getInt(const std::string &uuid, const std::string &key, const json &val) const {
	if (!val.is_number_integer()) {
		configError(uuid, "option '" + key + "' must be an integer");
	}
	return val.get<int>();
}

std::string IPassBuilder::getString(const std::string &uuid, const std::string &key, const json &val) const {
	if (!val.is_string()) {
		configError(uuid, "option '" + key + "' must be a string");
	}
	return val.get<std::string>();
}

std::string IPassBuilder::getEnum(const std::string &uuid, const std::string &key, const json &val,
								  std::initializer_list<const char *> allowed) const {
	std::string v = getString(uuid, key, val);
	for (const char *a : allowed) {
		if (v == a) {
			return v;
		}
	}
	configError(uuid, "option '" + key + "' must be one of " + joinQuoted(allowed) + ", got '" + v + "'");
}