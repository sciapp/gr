#ifdef __unix__
#define _XOPEN_SOURCE 700
#endif

#include <float.h>
#include <math.h>
#include <stdlib.h>

#include "test.h"

#include "gr.h"
#include "gr3.h"
#include "grm.h"

/* Test that data without any extent (constant values, a single row or column) can be plotted */

#define N 6
#define MAX_POINTS (N * N * N)

static double constant[MAX_POINTS];
static double increasing[MAX_POINTS];
static double nonuniform[N] = {1.0, 2.0, 4.0, 7.0, 8.0, 9.0};
static double values[MAX_POINTS];

static void push(grm_args_t *args, const char *key, int n, double *data)
{
  assert(grm_args_push(args, key, "nD", n, data));
}

static void assertPlot(grm_args_t *args, const char *kind, int cols, int rows, int expected_error)
{
  int result;

  assert(grm_args_push(args, "kind", "s", kind));
  result = grm_plot(args);
  if (result != (expected_error == GRM_ERROR_NONE) || grm_get_error_code() != expected_error)
    {
      fprintf(stderr, "kind \"%s\" with %d x %d values: result %d, error %d, expected error %d\n", kind, cols, rows,
              result, grm_get_error_code(), expected_error);
      assert(0);
    }
  grm_args_delete(args);
  /* Do not merge the data of the next plot into this one */
  grm_clear();
}

static void plotGrid(const char *kind, int cols, int rows, double *x, double *y, double *z)
{
  int is_polar = strstr(kind, "polar") != NULL;
  int is_contour = strncmp(kind, "contour", 7) == 0;
  grm_args_t *args = grm_args_new();

  push(args, is_polar ? "theta" : "x", cols, x);
  push(args, is_polar ? "r" : "y", rows, y);
  if (strcmp(kind, "quiver") == 0)
    {
      push(args, "u", cols * rows, z);
      push(args, "v", cols * rows, z);
    }
  else
    {
      push(args, "z", cols * rows, z);
    }
  /* A single row or column cannot be interpolated, only a single point is accepted as list of points */
  assertPlot(args, kind, cols, rows,
             is_contour && (cols == 1) != (rows == 1) ? GRM_ERROR_PLOT_COMPONENT_LENGTH_MISMATCH : GRM_ERROR_NONE);
}

static void plotPoints(const char *kind, int n, double *z)
{
  static double x[N] = {0.0, 1.0, 2.0, 0.0, 1.0, 2.0};
  static double y[N] = {0.0, 0.1, 0.0, 1.0, 1.2, 1.0};
  grm_args_t *args = grm_args_new();

  push(args, "x", n, x);
  push(args, "y", n, y);
  push(args, "z", n, z);
  assertPlot(args, kind, n, 1, GRM_ERROR_NONE);
}

static void plotVolume(const char *kind, int nx, int ny, int nz, double *c)
{
  grm_args_t *args = grm_args_new();

  push(args, "c", nx * ny * nz, c);
  assert(grm_args_push(args, "c_dims", "iii", nx, ny, nz));
  assertPlot(args, kind, nx, ny * nz, GRM_ERROR_NONE);
}

static void testPlots(double constant_value)
{
  const char *grid_kinds[] = {"heatmap", "marginal_heatmap", "contour",       "contourf",
                              "surface", "quiver",           "polar_heatmap", "nonuniform_polar_heatmap"};
  const char *point_kinds[] = {"tricontour", "trisurface"};
  const int dims[][2] = {{1, 1}, {1, N}, {N, 1}, {N, N}};
  size_t i, j;

  for (i = 0; i < MAX_POINTS; ++i) constant[i] = constant_value;
  for (i = 0; i < sizeof(grid_kinds) / sizeof(grid_kinds[0]); ++i)
    {
      for (j = 0; j < sizeof(dims) / sizeof(dims[0]); ++j)
        {
          plotGrid(grid_kinds[i], dims[j][0], dims[j][1], increasing, increasing, values);
          plotGrid(grid_kinds[i], dims[j][0], dims[j][1], increasing, increasing, constant);
        }
    }
  plotGrid("heatmap", N, N, constant, increasing, values);
  plotGrid("heatmap", N, N, increasing, constant, values);
  plotGrid("heatmap", 1, N, increasing, nonuniform, values);
  plotGrid("heatmap", N, 1, nonuniform, increasing, values);
  for (i = 0; i < sizeof(point_kinds) / sizeof(point_kinds[0]); ++i)
    {
      plotPoints(point_kinds[i], 1, values);
      plotPoints(point_kinds[i], N, values);
      plotPoints(point_kinds[i], N, constant);
    }
  plotVolume("volume", 1, 1, 1, values);
  plotVolume("volume", 1, 1, N, values);
  plotVolume("volume", 1, N, 1, values);
  plotVolume("volume", N, 1, 1, values);
  plotVolume("volume", 1, N, N, values);
  plotVolume("volume", N, N, N, constant);
}

static void testNonCubicIsosurface(void)
{
  plotVolume("isosurface", N, 2, 3, values);
  plotVolume("isosurface", 2, N, 3, values);
  plotVolume("isosurface", 3, 2, N, values);
  plotVolume("isosurface", N, 1, 1, values);
  plotVolume("isosurface", N, N, 1, values);
  plotVolume("isosurface", N, 1, N, values);
  plotVolume("isosurface", 1, N, N, values);
}

static void testOnlyNan(void)
{
  int i;

  for (i = 0; i < MAX_POINTS; ++i) constant[i] = NAN;
  plotGrid("heatmap", N, N, increasing, increasing, constant);
  plotGrid("heatmap", 1, 1, increasing, increasing, constant);
  plotGrid("heatmap", N, N, nonuniform, nonuniform, constant);
  /* The colorbar must be back if there is data again */
  plotGrid("heatmap", N, N, increasing, increasing, values);
}

static void assertWindowZ(double z_min, double z_max)
{
  double window[6];

  gr_inqwindow3d(&window[0], &window[1], &window[2], &window[3], &window[4], &window[5]);
  if (!(window[4] <= z_min && window[5] >= z_max && window[5] - window[4] <= 3 * (z_max - z_min)))
    {
      fprintf(stderr, "z window (%g, %g) does not fit to (%g, %g)\n", window[4], window[5], z_min, z_max);
      assert(0);
    }
}

static void testNegativeZ(void)
{
  static double z_max[] = {-5.0, 0.0};
  static double z[N * N];
  int i, j;

  for (i = 0; i < 2; ++i)
    {
      for (j = 0; j < N * N; ++j) z[j] = z_max[i] - j % N;
      plotGrid("surface", N, N, increasing, increasing, z);
      assertWindowZ(z_max[i] - (N - 1), z_max[i]);
      plotGrid("wireframe", N, N, increasing, increasing, z);
      assertWindowZ(z_max[i] - (N - 1), z_max[i]);
      plotPoints("trisurface", N, z);
      assertWindowZ(z_max[i] - (N - 1), z_max[i]);
      plotPoints("scatter3", N, z);
      assertWindowZ(z_max[i] - (N - 1), z_max[i]);
      plotPoints("line3", N, z);
      assertWindowZ(z_max[i] - (N - 1), z_max[i]);
    }
}

static void testNegativeVolume(void)
{
  int algorithm, i;

  gr_setprojectiontype(GR_PROJECTION_ORTHOGRAPHIC);
  gr_setwindow3d(-1, 1, -1, 1, -1, 1);
  gr_setorthographicprojection(-2, 2, -2, 2, -4, 4);
  gr_setspace3d(30, 60, 0, 0);
  for (i = 0; i < MAX_POINTS; ++i) constant[i] = -5.0 - i % 7;
  for (algorithm = 0; algorithm < 3; ++algorithm)
    {
      double d_min = -1, d_max = -1;
      double min_val[] = {-1, -1, -1}, max_val[] = {1, 1, 1};

      gr_cpubasedvolume(N, N, N, constant, algorithm, &d_min, &d_max, min_val, max_val);
      assert(d_max > d_min);
      if (algorithm == GR_VOLUME_EMISSION) assert(d_min < -1 && d_max <= 0);
      if (algorithm == GR_VOLUME_ABSORPTION) assert(d_min >= 0);
      if (algorithm == GR_VOLUME_MIP) assert(d_min >= -12 && d_max <= -5 + 1e-6);
    }
  plotVolume("volume", N, N, N, constant);
  plotVolume("volume", N, 1, N, constant);
  for (i = 0; i < MAX_POINTS; ++i) constant[i] = -3;
  plotVolume("volume", N, N, N, constant);
}

static int countTicks(double min, double max, double tick)
{
  axis_t axis = {NULL, min, max, tick, min, 0.0, 1, 0, NULL, NAN, 0, NULL, NAN, 1, -1};
  int num_ticks, i;

  gr_axis("Y", &axis);
  num_ticks = axis.num_ticks;
  for (i = 0; i < num_ticks; ++i) assert(isfinite(axis.ticks[i].value));
  assert(axis.num_tick_labels == num_ticks);
  gr_freeaxis(&axis);
  return num_ticks;
}

static void testAxis(void)
{
  assert(countTicks(0.0, 0.0, NAN) == 0);
  assert(countTicks(0.0, 0.0, 0.0) == 0);
  assert(countTicks(2.0, 2.0, 1.0) == 0);
  assert(countTicks(0.0, INFINITY, NAN) == 0);
  assert(countTicks(0.0, 1.0, 0.0) == 0);
  assert(countTicks(0.0, 1.0, 0.25) == 5);
  /* The ticks are closer to each other than neighboring floating point numbers */
  assert(countTicks(1.0, 1.0 + DBL_EPSILON, DBL_EPSILON / 5) <= 6);
}

static void testAdjustlimits(void)
{
  const double equal_limits[] = {0.0, 2.0, -3.5, 1e-9, -1e17};
  double min, max;
  size_t i;

  for (i = 0; i < sizeof(equal_limits) / sizeof(equal_limits[0]); ++i)
    {
      min = max = equal_limits[i];
      gr_adjustlimits(&min, &max);
      assert(min < equal_limits[i] && equal_limits[i] < max);
    }
  min = 0.12;
  max = 9.7;
  gr_adjustlimits(&min, &max);
  assert(min == 0.0 && max == 10.0);
}

static void testSurfaceMesh(void)
{
  float x[N], y[N], z[N * N];
  const int option = GR3_SURFACE_NORMALS | GR3_SURFACE_GRCOLOR;
  int mesh, i;

  for (i = 0; i < N; ++i) x[i] = y[i] = (float)i;
  for (i = 0; i < N * N; ++i) z[i] = (float)values[i];
  assert(gr3_createsurfacemesh(&mesh, 1, N, x, y, z, option) == GR3_ERROR_NONE);
  gr3_deletemesh(mesh);
  assert(gr3_createsurfacemesh(&mesh, N, 1, x, y, z, option) == GR3_ERROR_NONE);
  gr3_deletemesh(mesh);
  assert(gr3_createsurfacemesh(&mesh, 1, 1, x, y, z, option) == GR3_ERROR_NONE);
  gr3_deletemesh(mesh);
  assert(gr3_createsurfacemesh(&mesh, N, N, x, y, z, option) == GR3_ERROR_NONE);
  gr3_deletemesh(mesh);
  assert(gr3_createsurfacemesh(&mesh, 0, 0, x, y, z, option) == GR3_ERROR_INVALID_VALUE);
  gr3_geterror(1, NULL, NULL);
}

static void test(void)
{
  int i;

  for (i = 0; i < MAX_POINTS; ++i)
    {
      increasing[i] = i + 1;
      values[i] = (i * 7) % 11 + 1;
    }
  setenv("GKS_WSTYPE", "100", 1);

  testAdjustlimits();
  testAxis();
  testPlots(0.0);
  testPlots(-2.0);
  testNonCubicIsosurface();
  testOnlyNan();
  testNegativeZ();
  testNegativeVolume();
  testSurfaceMesh();
  grm_finalize();
}

DEFINE_TEST_MAIN
