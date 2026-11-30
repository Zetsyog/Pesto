#include "fixture.h"

// An NPDP-like nest (the shape of NPDP triang before its fix) whose
// initialization is under a condition on the outer iterator: CLooG splits gap
// into [0,1] and [2,n-1], so the clast has two top-level loops. TpzTiling can
// tile only one of them and must reject the scop.
int main(int argc, char **argv) {
	int n = dimension(argc, argv), seed = atoi(argv[2]);
	int output[CAPACITY][CAPACITY];
	int gap, j, k;
	init_matrix(output, seed);
#pragma scop
	for (gap = 0; gap < n; gap++) {
		for (j = gap; j < n; j++) {
			if (gap < 2) {
				output[j - gap][j] = 0;
			} else {
				output[j - gap][j] = 1000;
			}
			for (k = j - gap + 1; k < j; k++) {
				output[j - gap][j] = (output[j - gap][j] + output[j - gap][k] + output[k][j]) % 1000;
			}
		}
	}
#pragma endscop
	dump_matrix(output);
	return 0;
}
