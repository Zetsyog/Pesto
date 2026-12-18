/*
 * Pesto - A polyhedral loop nest optimizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2024 Clément Rossetti
 */

#include <pesto/log/logging.hpp>

#include <mutex>
#include <unordered_map>
#include <utility>

#include <spdlog/sinks/stdout_color_sinks.h>

namespace pesto::log {

namespace {

/* pesto's own registry: spdlog's global one belongs to the embedding program. */
struct Registry {
	std::mutex mutex;
	std::vector<spdlog::sink_ptr> sinks;
	std::unordered_map<std::string, std::shared_ptr<spdlog::logger>> loggers;
	spdlog::level::level_enum level = spdlog::level::info;

	Registry() {
		auto console = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
		console->set_pattern("[%T] [%^%l%$] [%n] %v");
		sinks = {console};
	}
};

Registry &registry() {
	static Registry registry;
	return registry;
}

} // namespace

const std::vector<spdlog::sink_ptr> &sinks() {
	return registry().sinks;
}

void set_sinks(std::vector<spdlog::sink_ptr> sinks) {
	auto &r = registry();
	const std::lock_guard<std::mutex> lock(r.mutex);
	r.sinks = std::move(sinks);
	for (auto &[name, logger] : r.loggers) {
		logger->sinks() = r.sinks;
	}
}

std::shared_ptr<spdlog::logger> get_logger(const std::string &name) {
	auto &r = registry();
	const std::lock_guard<std::mutex> lock(r.mutex);
	auto it = r.loggers.find(name);
	if (it != r.loggers.end()) {
		return it->second;
	}
	auto logger = std::make_shared<spdlog::logger>(name, r.sinks.begin(), r.sinks.end());
	logger->flush_on(spdlog::level::err);
	logger->set_level(r.level);
	r.loggers.emplace(name, logger);
	return logger;
}

void set_level(spdlog::level::level_enum level) {
	auto &r = registry();
	const std::lock_guard<std::mutex> lock(r.mutex);
	r.level = level;
	for (auto &sink : r.sinks) {
		sink->set_level(level);
	}
	for (auto &[name, logger] : r.loggers) {
		logger->set_level(level);
	}
}

void set_pattern(const std::string &pattern) {
	auto &r = registry();
	const std::lock_guard<std::mutex> lock(r.mutex);
	for (auto &sink : r.sinks) {
		sink->set_pattern(pattern);
	}
}

} // namespace pesto::log
