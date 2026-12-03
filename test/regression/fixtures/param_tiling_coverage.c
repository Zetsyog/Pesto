#include "fixture.h"

/* The statement outside the k loop runs at j = i + 1, where the k loop is empty.
 * param-tiling computes its tile bounds from the k loop only, so it would skip
 * those iterations (PolyBench nussinov, NPDP zuker): it must reject the scop. */
int main(int argc, char **argv) {
	int n = dimension(argc, argv);
	int output[CAPACITY][CAPACITY];
	int i, j, k;
	init_matrix(output, 5);
#pragma scop
	for (i = n - 2; i >= 0; i--)
		for (j = i + 1; j < n; j++) {
			output[i][j] = output[i][j - 1] + output[i + 1][j];
			for (k = i + 1; k < j; k++)
				output[i][j] += output[i][k] + output[k + 1][j];
		}
#pragma endscop
	dump_matrix(output);
	return 0;
}
