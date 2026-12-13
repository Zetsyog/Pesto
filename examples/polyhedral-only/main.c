// Example: isl, OpenScop and PolyLib, used directly.

#include <stdio.h>

#include <isl/ctx.h>
#include <isl/point.h>
#include <isl/set.h>
#include <osl/osl.h>
#include <polylib/polylibgmp.h>

static isl_stat count_point(isl_point *point, void *user) {
	++*(int *)user;
	isl_point_free(point);
	return isl_stat_ok;
}

int main(void) {
	// isl: the points of a triangle.
	isl_ctx *ctx = isl_ctx_alloc();
	isl_set *triangle = isl_set_read_from_str(ctx, "{ [i, j] : 0 <= i < 10 and 0 <= j <= i }");
	int points = 0;
	isl_set_foreach_point(triangle, count_point, &points);
	printf("isl: the triangle has %d points\n", points);
	isl_set_free(triangle);
	isl_ctx_free(ctx);

	// OpenScop: the same triangle as an iteration domain, 0 <= i <= 9 and 0 <= j <= i.
	// Columns: equality/inequality flag, i, j, constant.
	osl_relation_p domain = osl_relation_malloc(4, 4);
	osl_relation_set_type(domain, OSL_TYPE_DOMAIN);
	osl_relation_set_attributes(domain, 2, 0, 0, 0); // output (i, j), input, local, parameters
	int rows[4][4] = {{1, 1, 0, 0}, {1, -1, 0, 9}, {1, 0, 1, 0}, {1, 1, -1, 0}};
	for (int r = 0; r < 4; r++) {
		for (int c = 0; c < 4; c++) {
			osl_int_set_si(domain->precision, &domain->m[r][c], rows[r][c]);
		}
	}
	printf("osl: the domain\n");
	osl_relation_print(stdout, domain);
	osl_relation_free(domain);

	// PolyLib: the vertices of the triangle. Columns: flag, i, j, constant.
	Matrix *constraints = Matrix_Alloc(4, 4);
	for (int r = 0; r < 4; r++) {
		for (int c = 0; c < 4; c++) {
			value_set_si(constraints->p[r][c], rows[r][c]);
		}
	}
	Polyhedron *polyhedron = Constraints2Polyhedron(constraints, 1024);
	printf("polylib: %u vertices\n", polyhedron->NbRays);
	Polyhedron_Free(polyhedron);
	Matrix_Free(constraints);
	return 0;
}
