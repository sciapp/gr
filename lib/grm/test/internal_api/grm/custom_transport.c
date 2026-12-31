#ifdef __unix__
#define _XOPEN_SOURCE 700
#endif

#include <stdlib.h>

#include "test.h"

#include "grm.h"
#include "grm/memwriter_int.h"

/* Test sending and receiving data with custom functions */

static char last_message[4096];
/* Custom send functions return a non-zero value on success */
static int send_result = 1;

static int customSend(const char *name, unsigned int id, const char *message)
{
  (void)name;
  (void)id;
  assert(strlen(message) < sizeof(last_message));
  strcpy(last_message, message);
  return send_result;
}

static const char *customRecv(const char *name, unsigned int id)
{
  (void)name;
  (void)id;
  return last_message;
}

static void testMemwriterBounds(void)
{
  Memwriter *memwriter = memwriterNew();

  assert(memwriter != NULL);
  assert(memwriterPuts(memwriter, "abcdef") == GRM_ERROR_NONE);
  /* Ranges outside of the written data must not be touched */
  assert(memwriterErase(memwriter, 0, 7) != GRM_ERROR_NONE);
  assert(memwriterErase(memwriter, 7, 1) != GRM_ERROR_NONE);
  assert(memwriterErase(memwriter, -1, 1) != GRM_ERROR_NONE);
  assert(memwriterErase(memwriter, 0, -1) != GRM_ERROR_NONE);
  assert(memwriterReplace(memwriter, 4, 3, "x") != GRM_ERROR_NONE);
  assert(memwriterSize(memwriter) == 6);
  assert(memwriterReplace(memwriter, 1, 2, "xyz") == GRM_ERROR_NONE);
  assert(memwriterErase(memwriter, 0, 1) == GRM_ERROR_NONE);
  assert(memwriterPutc(memwriter, '\0') == GRM_ERROR_NONE);
  assert(strcmp(memwriterBuf(memwriter), "xyzdef") == 0);
  assert(memwriterErase(memwriter, 0, 7) == GRM_ERROR_NONE);
  assert(memwriterSize(memwriter) == 0);
  memwriterDelete(memwriter);
}

static void testRecv(void)
{
  void *sender = grm_open(GRM_SENDER, "test", 1, NULL, customSend);
  void *receiver = grm_open(GRM_RECEIVER, "test", 1, customRecv, NULL);
  int i;

  assert(sender != NULL && receiver != NULL);
  /* Receive multiple messages with the same handle */
  for (i = 40; i < 43; ++i)
    {
      int value = 0;
      grm_args_t *args;

      assert(grm_send(sender, "o(value:i)", i));
      args = grm_recv(receiver, NULL);
      assert(args != NULL);
      assert(grm_args_values(args, "value", "i", &value));
      assert(value == i);
      grm_args_delete(args);
    }
  grm_close(receiver);
  grm_close(sender);
}

static void testSendRef(void)
{
  void *sender = grm_open(GRM_SENDER, "test", 1, NULL, customSend);
  void *receiver = grm_open(GRM_RECEIVER, "test", 1, customRecv, NULL);
  double x[] = {1.0, 2.0, 3.0};
  const char *labels[] = {"a", "b"};
  const char *kind;
  grm_args_t *args;
  int n = 7, i;

  assert(sender != NULL && receiver != NULL);
  /* All calls return 1 on success, no matter if the data is part of an object or not */
  assert(grm_send_ref(sender, "series", 'O', "[", 0) == 1);
  assert(grm_send_ref(sender, "x", 'D', x, 3) == 1);
  assert(grm_send_ref(sender, NULL, 'O', ",", 0) == 1);
  assert(grm_send_ref(sender, "x", 'D', x, 3) == 1);
  assert(grm_send_ref(sender, NULL, 'O', "]", 0) == 1);
  assert(grm_send_ref(sender, "labels", 'S', labels, 2) == 1);
  assert(grm_send_ref(sender, "n", 'i', &n, 1) == 1);
  assert(grm_send_ref(sender, "kind", 's', "line", 0) == 1);
  assert(grm_send_ref(sender, NULL, '\0', NULL, 0) == 1);

  args = grm_recv(receiver, NULL);
  assert(args != NULL);
  assert(grm_args_values(args, "n", "i", &i) && i == n);
  assert(grm_args_values(args, "kind", "s", &kind) && strcmp(kind, "line") == 0);
  grm_args_delete(args);

  /* A failing send function must be reported */
  send_result = 0;
  assert(grm_send_ref(sender, "n", 'i', &n, 1) == 1);
  assert(grm_send_ref(sender, NULL, '\0', NULL, 0) == 0);
  send_result = 1;

  grm_close(receiver);
  grm_close(sender);
}

static void test(void)
{
  testMemwriterBounds();
  testRecv();
  testSendRef();
  grm_finalize();
}

DEFINE_TEST_MAIN
