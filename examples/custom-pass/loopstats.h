// Example: the C interface of libloopstats.

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

struct LoopStats {
	int statements;
	int max_schedule_depth;
};

// Runs Pluto, then LoopStatsPass, on the SCoP of C code. Returns 0 on success.
__attribute__((visibility("default"))) int loopstats_run(const char *code, struct LoopStats *stats);

#ifdef __cplusplus
}
#endif
