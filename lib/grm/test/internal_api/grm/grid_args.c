#ifdef __unix__
#define _XOPEN_SOURCE 700
#endif

#include <stdlib.h>

#include "test.h"

#include "grm.h"

/* Test plotting argument containers which are positioned by a grid */

#define N 4

static void test(void)
{
  double x[] = {1.0, 2.0, 3.0}, y[] = {3.0, 1.0, 2.0};
  grm_args_t *subplots[N], *args;
  grm_grid_t *grid;
  double *subplot;
  unsigned int length;
  int i;

  setenv("GKS_WSTYPE", "100", 1);

  assert(grm_grid_new(2, 2, &grid) == GRM_ERROR_NONE);
  for (i = 0; i < N; ++i)
    {
      subplots[i] = grm_args_new();
      assert(grm_args_push(subplots[i], "x", "nD", 3, x));
      assert(grm_args_push(subplots[i], "y", "nD", 3, y));
      assert(grm_grid_set_element_args(i / 2, i % 2, subplots[i], grid) == GRM_ERROR_NONE);
      /* The grid must not leave internal keys in the container */
      assert(!grm_args_contains(subplots[i], "grid_element"));
    }
  grm_grid_finalize(grid);

  for (i = 0; i < N; ++i)
    {
      assert(grm_args_first_value(subplots[i], "subplot", "D", &subplot, &length));
      assert(length == 4);
      assert(subplot[0] == 0.5 * (i % 2) && subplot[1] == subplot[0] + 0.5);
      assert(subplot[2] == 0.5 * (1 - i / 2) && subplot[3] == subplot[2] + 0.5);
    }

  args = grm_args_new();
  assert(grm_args_push(args, "subplots", "nA", N, subplots));
  assert(grm_plot(args) == 1);
  assert(grm_get_error_code() == GRM_ERROR_NONE);

  grm_args_delete(args);
  grm_grid_delete(grid);
  grm_finalize();
}

DEFINE_TEST_MAIN
