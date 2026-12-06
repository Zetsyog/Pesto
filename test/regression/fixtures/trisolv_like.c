#include "fixture.h"

// trisolv's shape: x[i] is set before the j loop and finished after it, so the
// skew x = i + j, y = j needs a value of j for those two statements.
int main(int argc, char **argv) {
	int n = dimension(argc, argv), seed = atoi(argv[2]);
	int L[CAPACITY][CAPACITY];
	int b[CAPACITY], x[CAPACITY];
	int i, j;
	init_matrix(L, seed);
	for (i = 0; i < CAPACITY; ++i) {
		b[i] = (seed + 7 * i) % 13;
		x[i] = -1;
	}
#pragma scop
	for (i = 0; i < n; ++i) {
		x[i] = b[i];
		for (j = 0; j < i; ++j)
			x[i] = (x[i] - L[i][j] * x[j]) % 1009;
		x[i] = x[i] / 2 + L[i][i];
	}
#pragma endscop
	dump_vector(x);
	return 0;
}
