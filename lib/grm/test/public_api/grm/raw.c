#include "gr.h"
#include "grm.h"


static const char *graphics_filename = "gr.xml.base64";


/* Create a small graphics export and encode it as base64 (without line breaks) */
static void create_example_graphics_export(void)
{
  static const char base64_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const char *xml_filename = "gr.xml";
  double x[] = {0.0, 1.0};
  unsigned char block[3];
  size_t length;
  FILE *xml_file, *base64_file;

  gr_begingraphics((char *)xml_filename);
  gr_polyline(sizeof(x) / sizeof(x[0]), x, x);
  gr_endgraphics();

  xml_file = fopen(xml_filename, "rb");
  base64_file = fopen(graphics_filename, "wb");
  while (xml_file != NULL && base64_file != NULL && (length = fread(block, 1, 3, xml_file)) > 0)
    {
      if (length < 3) block[2] = 0;
      if (length < 2) block[1] = 0;
      fputc(base64_chars[block[0] >> 2], base64_file);
      fputc(base64_chars[((block[0] & 0x03) << 4) | (block[1] >> 4)], base64_file);
      fputc(length > 1 ? base64_chars[((block[1] & 0x0f) << 2) | (block[2] >> 6)] : '=', base64_file);
      fputc(length > 2 ? base64_chars[block[2] & 0x3f] : '=', base64_file);
    }
  if (xml_file != NULL) fclose(xml_file);
  if (base64_file != NULL) fclose(base64_file);
}


static void test_raw(void)
{
  FILE *graphics_file;
  long graphics_file_size;
  char *graphics_data;
  grm_args_t *args;

  graphics_file = fopen(graphics_filename, "r");
  if (graphics_file == NULL)
    {
      create_example_graphics_export();
      graphics_file = fopen(graphics_filename, "r");
    }
  if (graphics_file == NULL)
    {
      fprintf(stderr, "Could not open \"%s\"\n", graphics_filename);
      return;
    }
  fseek(graphics_file, 0, SEEK_END);
  graphics_file_size = ftell(graphics_file);
  rewind(graphics_file);
  graphics_data = malloc(graphics_file_size + 1);
  graphics_file_size = fread(graphics_data, 1, graphics_file_size, graphics_file);
  graphics_data[graphics_file_size] = '\0';
  fclose(graphics_file);

  args = grm_args_new();
  grm_args_push(args, "raw", "s", graphics_data);
  grm_plot(args);
  printf("Press any key to continue...\n");
  getchar();

  grm_args_delete(args);
  free(graphics_data);
  grm_finalize();
}


int main(void)
{
  test_raw();

  return 0;
}
