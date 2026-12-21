#include "fixture.h"

int main(int argc, char **argv) {
	int n = dimension(argc, argv), seed = atoi(argv[2]);
	int input[CAPACITY][CAPACITY], output[CAPACITY][CAPACITY], sums[CAPACITY];
	int i, j;
	init_matrix(input, seed);
	init_matrix(output, 11);
	for (i = 0; i < CAPACITY; ++i)
		sums[i] = seed;
#pragma scop
	for (i = 0; i < n; ++i)
		for (j = 0; j < n; ++j) {
			sums[j % 4] = 3 * sums[j % 4] % 1009 + input[i][j];
			output[i][j] = sums[j % 4] - input[i % 3][j];
		}
#pragma endscop
	dump_vector(sums);
	dump_matrix(output);
	return 0;
}
