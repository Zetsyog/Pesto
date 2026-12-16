/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <stdexcept>

#include "pipeline/IPassBuilder.hpp"

using namespace pesto::pipeline;

IPassBuilder::IPassBuilder() {
	logger_ = log::get_logger("pass-builder");
}
IPassBuilder::~IPassBuilder() {}

void IPassBuilder::config_error(const std::string &uuid, const std::string &msg) const {
	// Not logged here: the CLI logs the exception once.
	throw std::invalid_argument("pass '" + uuid + "': " + msg);
}

static std::string join_quoted(std::initializer_list<const char *> names) {
	std::string out;
	for (const char *n : names) {
		out += (out.empty() ? "'" : ", '") + std::string(n) + "'";
	}
	return out;
}

void IPassBuilder::check_keys(const std::string &uuid, const Json &j, std::initializer_list<const char *> known) const {
	if (!j.is_object()) {
		config_error(uuid, "the pass configuration must be a JSON object");
	}
	for (auto &[key, val] : j.items()) {
		(void)val;
		if (key == "uuid") {
			continue;
		}
		bool is_ok = false;
		for (const char *k : known) {
			is_ok = is_ok || key == k;
		}
		if (!is_ok) {
			config_error(uuid,
						 "unknown option '" + key + "'" +
							 (known.size() ? " (expected one of " + join_quoted(known) + ")" : " (it takes none)"));
		}
	}
}

bool IPassBuilder::get_bool(const std::string &uuid, const std::string &key, const Json &val) const {
	if (!val.is_boolean()) {
		config_error(uuid, "option '" + key + "' must be a boolean");
	}
	return val.get<bool>();
}

int IPassBuilder::get_int(const std::string &uuid, const std::string &key, const Json &val) const {
	if (!val.is_number_integer()) {
		config_error(uuid, "option '" + key + "' must be an integer");
	}
	return val.get<int>();
}

std::string IPassBuilder::get_string(const std::string &uuid, const std::string &key, const Json &val) const {
	if (!val.is_string()) {
		config_error(uuid, "option '" + key + "' must be a string");
	}
	return val.get<std::string>();
}

std::string IPassBuilder::get_enum(const std::string &uuid, const std::string &key, const Json &val,
								   std::initializer_list<const char *> allowed) const {
	std::string v = get_string(uuid, key, val);
	for (const char *a : allowed) {
		if (v == a) {
			return v;
		}
	}
	config_error(uuid, "option '" + key + "' must be one of " + join_quoted(allowed) + ", got '" + v + "'");
}