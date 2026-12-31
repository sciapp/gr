#ifndef TEST_H_INCLUDED
#define TEST_H_INCLUDED

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef NDEBUG
#define DEFINE_TEST_MAIN                                                                  \
  int main(void)                                                                          \
  {                                                                                       \
    const char *force_color = getenv("CLICOLOR_FORCE");                                   \
                                                                                          \
    test();                                                                               \
                                                                                          \
    if (isatty(fileno(stdout)) || (force_color != NULL && strcmp(force_color, "1") == 0)) \
      {                                                                                   \
        printf("\033[32;1mAll tests passed!\033[0m\n");                                   \
      }                                                                                   \
    else                                                                                  \
      {                                                                                   \
        printf("All tests passed!\n");                                                    \
      }                                                                                   \
                                                                                          \
    return 0;                                                                             \
  }
#else
#define DEFINE_TEST_MAIN                                \
  int main(void)                                        \
  {                                                     \
    fprintf(stderr, "Please compile in debug mode!\n"); \
                                                        \
    return 1;                                           \
  }
#endif

#endif /* ifndef TEST_H_INCLUDED */
