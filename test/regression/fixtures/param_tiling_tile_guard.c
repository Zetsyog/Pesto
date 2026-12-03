#include "fixture.h"

/* Pluto tiles the statement after the k loop by j / 32 and places it with a
 * guard on its tile loop. param-tiling replaces that loop with parametric tiles
 * and would keep the guard unchanged (NPDP counting_im): it must reject the
 * scop. */
int main(int argc, char **argv) {
	int n = dimension(argc, argv);
	int output[CAPACITY][CAPACITY];
	int i, j, k;
	init_matrix(output, 5);
#pragma scop
	for (i = n - 2; i >= 1; i--)
		for (j = i + 2; j < n; j++) {
			for (k = i; k <= j - 1; k++)
				output[i][j] += output[i][k - 1] + output[k + 1][j - 1];
			output[i][j] = output[i][j] + output[i][j - 1];
		}
#pragma endscop
	dump_matrix(output);
	return 0;
}
