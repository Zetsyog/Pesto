#include <stdio.h>

#ifndef N
#define N 200
#endif

double A[N][N], B[N][N], C[N][N];

int main(void) {
	int i, j, k;
	int n = N;

	for (i = 0; i < n; i++) {
		for (j = 0; j < n; j++) {
			A[i][j] = (i * j) % 7;
			B[i][j] = (i + j) % 5;
			C[i][j] = 0;
		}
	}

#pragma scop
	for (i = 0; i < n; i++) {
		for (j = 0; j < n; j++) {
			for (k = 0; k < n; k++) {
				C[i][j] += A[i][k] * B[k][j];
			}
		}
	}
#pragma endscop

	// Print every value so that a wrong result is detected.
	for (i = 0; i < n; i++) {
		for (j = 0; j < n; j++) {
			printf("%.1f\n", C[i][j]);
		}
	}
	return 0;
}
