void tri(int N, double A[N][N], double B[N][N]) {
#pragma scop
	for (int i = 0; i < N; i++)
		for (int j = 0; j <= i; j++)
			A[i][j] = A[i][j] + B[j][i];
#pragma endscop
}
