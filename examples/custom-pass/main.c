// Example: a C program using libloopstats.

#include <stdio.h>

#include "loopstats.h"

static const char kKernel[] = "#pragma scop\n"
							  "for (t = 0; t < T; t++)\n"
							  "  for (i = 1; i < N - 1; i++)\n"
							  "    B[i] = (A[i - 1] + A[i] + A[i + 1]) / 3;\n"
							  "for (i = 1; i < N - 1; i++)\n"
							  "  A[i] = B[i];\n"
							  "#pragma endscop\n";

int main(void) {
	struct LoopStats stats;
	if (loopstats_run(kKernel, &stats) != 0) {
		fprintf(stderr, "loopstats_run failed\n");
		return 1;
	}
	printf("%d statement(s), schedule depth %d\n", stats.statements, stats.max_schedule_depth);
	return stats.statements == 2 ? 0 : 1;
}
