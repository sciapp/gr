#ifdef __unix__
#define _XOPEN_SOURCE 700
#endif

#include <stdlib.h>

#include "test.h"

#include "grm.h"

/* Test that invalid calls of the C API return an error instead of crashing */

#define N 6

static double x[N] = {1.0, 2.0, 3.0, 4.0, 5.0, 6.0};
static double y[N] = {2.0, 4.0, 1.0, 5.0, 3.0, 6.0};
static double z[N * N];

static grm_args_t *newArgs(const char *kind, const char *keys, int z_length)
{
  grm_args_t *args = grm_args_new();

  assert(args != NULL);
  assert(grm_args_push(args, "kind", "s", kind));
  if (strchr(keys, 'x')) assert(grm_args_push(args, "x", "nD", N, x));
  if (strchr(keys, 'y')) assert(grm_args_push(args, "y", "nD", N, y));
  if (strchr(keys, 'z')) assert(grm_args_push(args, "z", "nD", z_length, z));
  if (strchr(keys, 't')) assert(grm_args_push(args, "theta", "nD", N, x));
  if (strchr(keys, 'r')) assert(grm_args_push(args, "r", "nD", N, y));
  return args;
}

static void assertPlot(const char *kind, const char *keys, int z_length, int expected_error)
{
  grm_args_t *args = newArgs(kind, keys, z_length);
  int result = grm_plot(args);

  if (result != (expected_error == 0) || grm_get_error_code() != expected_error)
    {
      fprintf(stderr, "kind \"%s\" with \"%s\": result %d, error %d, expected error %d\n", kind, keys, result,
              grm_get_error_code(), expected_error);
      assert(0);
    }
  grm_args_delete(args);
  /* Do not merge the data of the next plot into this one */
  grm_clear();
}

static void testNoFigure(void)
{
  int a, b, c, d;
  grm_tooltip_info_t *tooltip;

  assert(grm_render() == 0);
  assert(grm_get_error_code() == GRM_ERROR_PLOT_MISSING_DATA);
  assert(grm_process_tree() == 0);
  assert(grm_export("does_not_exist.png", 0) == 0);
  assert(fopen("does_not_exist.png", "r") == NULL);
  assert(grm_get_box(10, 10, 100, 100, 0, &a, &b, &c, &d) == 0);
  assert(grm_is3d(100, 100) == 0);
  grm_get_hover_mode(100, 100, 0);
  tooltip = grm_get_tooltip(100, 100);
  assert(tooltip != NULL && tooltip->x_px == -1 && tooltip->y_px == -1);
  free(tooltip);
}

static void testMissingData(void)
{
  const char *polar_kinds[] = {"polar_line", "polar_scatter", "polar_histogram", "polar_heatmap"};
  const char *xy_kinds[] = {"line", "stairs", "hexbin", "quiver", "shade"};
  const char *xyz_kinds[] = {"contour", "contourf", "heatmap", "line3", "scatter3", "surface", "tricontour"};
  size_t i;

  for (i = 0; i < sizeof(polar_kinds) / sizeof(polar_kinds[0]); ++i)
    {
      assertPlot(polar_kinds[i], "", 0, GRM_ERROR_PLOT_MISSING_DATA);
      assertPlot(polar_kinds[i], "xy", 0, GRM_ERROR_PLOT_MISSING_DATA);
    }
  for (i = 0; i < sizeof(xy_kinds) / sizeof(xy_kinds[0]); ++i)
    assertPlot(xy_kinds[i], "", 0, GRM_ERROR_PLOT_MISSING_DATA);
  for (i = 0; i < sizeof(xyz_kinds) / sizeof(xyz_kinds[0]); ++i)
    assertPlot(xyz_kinds[i], "xy", 0, GRM_ERROR_PLOT_MISSING_DATA);

  assertPlot("volume", "xyz", N, GRM_ERROR_PLOT_MISSING_DATA);
  assertPlot("heatmap", "xyz", N, GRM_ERROR_PLOT_COMPONENT_LENGTH_MISMATCH);
  assertPlot("surface", "xyz", 1, GRM_ERROR_PLOT_COMPONENT_LENGTH_MISMATCH);
  assertPlot("polar_heatmap", "trz", N, GRM_ERROR_PLOT_COMPONENT_LENGTH_MISMATCH);
  assertPlot("no_kind", "xy", 0, GRM_ERROR_PLOT_UNKNOWN_KIND);
}

static void testValidPlots(void)
{
  assertPlot("line", "xy", 0, 0);
  assertPlot("polar_line", "tr", 0, 0);
  assertPlot("heatmap", "xz", N * N, GRM_ERROR_NONE);
  /* `nonuniform_heatmap` is an alias of `heatmap` */
  assertPlot("nonuniform_heatmap", "xz", N * N, GRM_ERROR_NONE);
}

static void test(void)
{
  int i;

  for (i = 0; i < N * N; ++i) z[i] = (i * 7) % 11;
  setenv("GKS_WSTYPE", "100", 1);

  testNoFigure();
  testMissingData();
  testValidPlots();
  grm_finalize();
  testNoFigure();
}

DEFINE_TEST_MAIN
