#define _POSIX_C_SOURCE 200112L

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#if defined(_WIN32)
#define STRSAFE_NO_DEPRECATE
#define _CRT_NON_CONFORMING_WCSTOK
#define __STRSAFE__NO_INLINE
#include <windows.h>
#include <strsafe.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <pwd.h>
#endif

#include "gks.h"
#include "gkscore.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define POINT_INC 1000

#define MAX_NUM_USER_FONTS 100
#ifndef MAXPATHLEN
#define MAXPATHLEN 1024
#endif

#ifndef NO_FT

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_XFREE86_H
#include FT_OUTLINE_H
#include FT_BBOX_H
#include FT_TRUETYPE_TABLES_H

#define nint(a) ((int)(a + 0.5))

#define WC_to_NDC(xw, yw, tnr, xn, yn)     \
  xn = gkss->a[tnr] * (xw) + gkss->b[tnr]; \
  yn = gkss->c[tnr] * (yw) + gkss->d[tnr]

#define NDC_to_WC(xn, yn, tnr, xw, yw)       \
  xw = ((xn) - gkss->b[tnr]) / gkss->a[tnr]; \
  yw = ((yn) - gkss->d[tnr]) / gkss->c[tnr]

#ifndef GKS_UNUSED
#define GKS_UNUSED(x) (void)(x)
#endif

static const FT_String *gks_font_list_pfb[] = {
    "NimbusRomNo9L-Regu", /* 1: Times New Roman */
    "NimbusRomNo9L-ReguItal",
    "NimbusRomNo9L-Medi",
    "NimbusRomNo9L-MediItal",
    "NimbusSanL-Regu", /* 5: Helvetica */
    "NimbusSanL-ReguItal",
    "NimbusSanL-Bold",
    "NimbusSanL-BoldItal",
    "NimbusMonL-Regu", /* 9: Courier */
    "NimbusMonL-ReguObli",
    "NimbusMonL-Bold",
    "NimbusMonL-BoldObli",
    "StandardSymL",     /* 13: Symbol */
    "URWBookmanL-Ligh", /* 14: Bookman Light */
    "URWBookmanL-LighItal",
    "URWBookmanL-DemiBold",
    "URWBookmanL-DemiBoldItal",
    "CenturySchL-Roma", /* 18: New Century Schoolbook Roman */
    "CenturySchL-Ital",
    "CenturySchL-Bold",
    "CenturySchL-BoldItal",
    "URWGothicL-Book", /* 22: Avant Garde Book */
    "URWGothicL-BookObli",
    "URWGothicL-Demi",
    "URWGothicL-DemiObli",
    "URWPalladioL-Roma", /* 26: Palatino */
    "URWPalladioL-Ital",
    "URWPalladioL-Bold",
    "URWPalladioL-BoldItal",
    "URWChanceryL-MediItal", /* 30: Zapf Chancery */
    "Dingbats"               /* 31: Zapf Dingbats */
};

static const FT_String *gks_font_list_ttf[] = {
    NULL,         NULL,         NULL, NULL, NULL, NULL, NULL, NULL,
    NULL,         NULL,         NULL, NULL, NULL, NULL, NULL, NULL,
    NULL,         NULL,         NULL, NULL, NULL, NULL, NULL, NULL,
    NULL,         NULL,         NULL, NULL, NULL, NULL, NULL, "CMUSerif-Math",
    "DejaVuSans", "STIXTwoMath"};

static char gks_font_list_user_defined[MAX_NUM_USER_FONTS][MAXPATHLEN];

static FT_Face font_face_cache_pfb[] = {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
                                        NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
                                        NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL};

static FT_Face font_face_cache_ttf[sizeof(gks_font_list_ttf) / sizeof(gks_font_list_ttf[0])] = {NULL};

static FT_Face font_face_cache_user_defined[MAX_NUM_USER_FONTS] = {0};

/* TODO: Add fallback fonts for non-Latin languages */
static const char *fallback_font_list[] = {NULL, NULL};
static int fallback_font_reference_list[] = {232, 233}; /* CMUSerif-Math, DejaVuSans */

static FT_Face fallback_font_faces[] = {NULL, NULL};
static const unsigned int NUM_FALLBACK_FACES = sizeof(fallback_font_faces) / sizeof(fallback_font_faces[0]);

static int isSymbolFont = 0;

static const int map[] = {22, 9,  5, 14, 18, 26, 13, 1, 24, 11, 7, 16, 20, 28, 13, 3,
                          23, 10, 6, 15, 19, 27, 13, 2, 25, 12, 8, 17, 21, 29, 13, 4};

static const double caps[] = {0.662, 0.653, 0.676, 0.669, 0.718, 0.718, 0.718, 0.718, 0.562, 0.562, 0.562,
                              0.562, 0.667, 0.681, 0.681, 0.681, 0.681, 0.722, 0.722, 0.722, 0.722, 0.740,
                              0.740, 0.740, 0.740, 0.692, 0.692, 0.681, 0.681, 0.587, 0.692};

static FT_Bool init = 0;
static FT_Library library;

static unsigned char **ft_font_file_pointer = NULL;
static int ft_num_font_files = 0;

double horiAdvance = 0, vertAdvance = 0;

static unsigned int npoints = 0, maxpoints = 0;
static double *xpoint = NULL, *ypoint = NULL;

static int num_opcodes = 0;
static int *opcodes = NULL;

static double pen_x = 0;
static double glyph_scale = 1; /* scales glyphs of fallback fonts to the units of the current font */

#if defined(_WIN32)
typedef wchar_t ft_path_char_t;
#else
typedef char ft_path_char_t;
#endif

static const ft_path_char_t *system_font_directories[] = {
#if defined(_WIN32)
    L"\\Fonts", NULL
#elif defined(__APPLE__)
    "/opt/local/share/fonts", "/Library/Fonts/", "/System/Library/Fonts/", NULL
#else
    "/usr/X11R6/lib/X11/fonts/TTF/",
    "/usr/X11/lib/X11/fonts",
    "/usr/share/fonts/",
    "/usr/local/share/fonts/",
    "/usr/lib/openoffice/share/fonts/truetype/",
    NULL
#endif
};

static size_t ft_open_font(ft_path_char_t *fname)
{
  FILE *f;
  size_t size;
#ifdef _WIN32
  f = _wfopen(fname, L"rb");
#else
  f = fopen(fname, "rb");
#endif
  if (!f)
    {
      return 0;
    }
  fseek(f, 0L, SEEK_END);
  size = ftell(f);
  rewind(f);
  if (size)
    {
      ft_font_file_pointer =
          (unsigned char **)gks_realloc(ft_font_file_pointer, (ft_num_font_files + 1) * (int)sizeof(char *));
      ft_font_file_pointer[ft_num_font_files] = (unsigned char *)gks_malloc((int)size);
      fread(ft_font_file_pointer[ft_num_font_files], 1, size, f);
      ft_num_font_files++;
    }
  fclose(f);
  return size;
}

static void ft_close_all_fonts(void)
{
  int i;
  for (i = 0; i < ft_num_font_files; i++)
    {
      gks_free(ft_font_file_pointer[i]);
    }
  gks_free(ft_font_file_pointer);
}

static const ft_path_char_t *user_font_directories[] = {
#if defined(_WIN32)
    L"\\AppData\\Local\\Microsoft\\Windows\\Fonts", NULL
#elif defined(__APPLE__)
    "Library/Fonts", NULL
#else
    ".local/share/fonts", ".fonts", NULL
#endif
};

static FT_Error set_glyph(FT_Face face, FT_UInt codepoint, FT_UInt *previous, FT_Vector *pen, FT_Bool vertical,
                          FT_Matrix *rotation, FT_Vector *bearing, FT_Int halign, FT_GlyphSlot *glyph_slot_ptr);
static void gks_ft_init_fallback_faces(void);
static void utf_to_unicode(FT_Bytes str, FT_UInt *unicode_string, FT_UInt *length);
static int is_combining_mark(FT_UInt c);
static FT_Long ft_min(FT_Long a, FT_Long b);
static FT_Long ft_max(FT_Long a, FT_Long b);

static FT_Long ft_min(FT_Long a, FT_Long b)
{
  return a > b ? b : a;
}

static FT_Long ft_max(FT_Long a, FT_Long b)
{
  return a > b ? a : b;
}

static int ft_join_path(ft_path_char_t *result, size_t size, const ft_path_char_t *first, const ft_path_char_t *second)
{
#if defined(_WIN32)
  const char delim = '\\';
  if (wcslen(first) + wcslen(second) + 1 >= MAXPATHLEN)
    {
      return 0;
    }

  StringCbPrintfW(result, size * sizeof(wchar_t), L"%ws%c%ws", first, delim, second);
  return 1;
#else
  const char delim = '/';
  if (strlen(first) + strlen(second) + 1 >= MAXPATHLEN)
    {
      return 0;
    }

  snprintf(result, size, "%s%c%s", first, delim, second);
  return 1;
#endif
}

static int ft_is_absolute_path(const ft_path_char_t *path)
{
#ifndef _WIN32
  return (path[0] == '/');
#else
  return (path[0] == '\\' || (path[0] && path[1] == ':' && path[2] == '\\'));
#endif
}

static int ft_search_file_in_dir(const ft_path_char_t *base_dir, const ft_path_char_t *filename, ft_path_char_t *result,
                                 int recursive)
{
  ft_path_char_t path[MAXPATHLEN];
#if defined(_WIN32)
  WIN32_FIND_DATAW file;
  HANDLE handle = NULL;

  if (!ft_join_path(path, MAXPATHLEN, base_dir, L"*.*") ||
      (handle = FindFirstFileW(path, &file)) == INVALID_HANDLE_VALUE)
    {
      return 0;
    }

  do
    {
      if (wcsncmp(file.cFileName, L".", MAXPATHLEN) == 0 || wcsncmp(file.cFileName, L"..", MAXPATHLEN) == 0 ||
          !ft_join_path(path, MAXPATHLEN, base_dir, file.cFileName))
        {
          continue;
        }
      if (recursive && file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
          if (ft_search_file_in_dir(path, filename, result, recursive))
            {
              FindClose(handle);
              return 1;
            }
        }
      else if (!(file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
               (file.dwFileAttributes & (FILE_ATTRIBUTE_NORMAL | FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_ARCHIVE)))
        {
          if (wcsncmp(file.cFileName, filename, MAXPATHLEN) == 0)
            {
              StringCbCopyW(result, MAXPATHLEN, path);
              FindClose(handle);
              return 1;
            }
        }
    }
  while (FindNextFileW(handle, &file));

  FindClose(handle);
#else
  DIR *dir;
  struct stat filestat;
  struct dirent *entry;

  if (!(dir = opendir(base_dir)))
    {
      return 0;
    }

  while ((entry = readdir(dir)) != NULL)
    {
      if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 ||
          !ft_join_path(path, MAXPATHLEN, base_dir, entry->d_name))
        {
          continue;
        }
      stat(path, &filestat);
      if (recursive && S_ISDIR(filestat.st_mode))
        {
          if (ft_search_file_in_dir(path, filename, result, recursive))
            {
              closedir(dir);
              return 1;
            }
        }
      else if (S_ISREG(filestat.st_mode))
        {
          if (strcmp(entry->d_name, filename) == 0)
            {
              strcpy(result, path);
              closedir(dir);
              return 1;
            }
        }
    }
  closedir(dir);
#endif
  return 0;
}

static int ft_find_font(const ft_path_char_t *filename, ft_path_char_t *result)
{
#if defined(_WIN32)
  const ft_path_char_t **font_directory;
  ft_path_char_t abspath[MAXPATHLEN];
  ft_path_char_t env[MAXPATHLEN];
  char reg_result_bytes[MAXPATHLEN];
  ft_path_char_t *gks_font_dir;
  const ft_path_char_t delim[2] = L";";
  long size = MAXPATHLEN;
  ft_path_char_t windir[MAXPATHLEN];
  HKEY registry_key;
  LSTATUS lResult;

  /* search paths from `GKS_FONT_DIRS` environment variable */
  if (GetEnvironmentVariableW(L"GKS_FONT_DIRS", env, MAXPATHLEN))
    {
      gks_font_dir = wcstok(env, delim);
      while (gks_font_dir)
        {
          if (ft_search_file_in_dir(gks_font_dir, filename, result, 0))
            {
              return 1;
            }
          gks_font_dir = wcstok(NULL, delim);
        }
    }

  /* search OS's user font directories */
  if (GetEnvironmentVariableW(L"USERPROFILE", env, MAXPATHLEN))
    {
      for (font_directory = user_font_directories; *font_directory; font_directory++)
        {
          if (!ft_join_path(abspath, MAXPATHLEN, env, *font_directory))
            {
              continue;
            }
          if (ft_search_file_in_dir(abspath, filename, result, 1))
            {
              return 1;
            }
        }
    }

  /* search OS's system font directories */
  lResult = RegOpenKeyEx(HKEY_CURRENT_USER, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders", 0,
                         KEY_QUERY_VALUE, &registry_key);

  if (lResult == ERROR_SUCCESS)
    {
      lResult = RegQueryValueExA(registry_key, "Fonts", NULL, NULL, reg_result_bytes, &size);
      if (lResult != ERROR_SUCCESS)
        {
          size = 0;
        }
      else
        {
          MultiByteToWideChar(CP_UTF8, 0, reg_result_bytes, -1, abspath, MAXPATHLEN);
        }
      RegCloseKey(registry_key);
    }
  else
    {
      size = 0;
    }

  if (!size)
    {
      if (!GetEnvironmentVariableW(L"WINDIR", windir, MAXPATHLEN))
        {
          StringCbCopyW(windir, MAXPATHLEN, L"C:\\Windows");
        }
      for (font_directory = system_font_directories; *font_directory; font_directory++)
        {
          if (!ft_join_path(abspath, MAXPATHLEN, windir, *font_directory))
            {
              continue;
            }
          if (ft_search_file_in_dir(abspath, filename, result, 1))
            {
              return 1;
            }
        }
    }
  else if (ft_search_file_in_dir(abspath, filename, result, 1))
    {
      return 1;
    }
#else
  const ft_path_char_t **font_directory;
  const ft_path_char_t delim[2] = ":";
  ft_path_char_t abspath[MAXPATHLEN];
  ft_path_char_t *gks_font_dir, *user_home;

  /* search paths from `GKS_FONT_DIRS` environment variable */
  if ((gks_font_dir = getenv("GKS_FONT_DIRS")) != NULL)
    {
      strncpy(abspath, gks_font_dir, MAXPATHLEN - 1);
      gks_font_dir = strtok(abspath, delim);
      while (gks_font_dir)
        {
          if (ft_search_file_in_dir(gks_font_dir, filename, result, 0))
            {
              return 1;
            }
          gks_font_dir = strtok(NULL, delim);
        }
    }

  /* search OS's user font directories */
  user_home = getenv("HOME");
  if (!user_home)
    {
      user_home = getpwuid(getuid())->pw_dir;
    }
  if (user_home)
    {
      for (font_directory = user_font_directories; *font_directory; font_directory++)
        {
          if (!ft_join_path(abspath, MAXPATHLEN, user_home, *font_directory))
            {
              continue;
            }
          if (ft_search_file_in_dir(abspath, filename, result, 1))
            {
              return 1;
            }
        }
    }

  for (font_directory = system_font_directories; *font_directory; font_directory++)
    {
      if (ft_search_file_in_dir(*font_directory, filename, result, 1))
        {
          return 1;
        }
    }
#endif
  return 0;
}

int gks_ft_bearing_x_direction = -1;

DLLEXPORT void gks_ft_set_bearing_x_direction(int direction)
{
  gks_ft_bearing_x_direction = direction;
}

DLLEXPORT void gks_ft_inq_bearing_x_direction(int *direction)
{
  *direction = gks_ft_bearing_x_direction;
}

/* load a glyph into the slot and compute bearing */
static FT_Error set_glyph(FT_Face face, FT_UInt codepoint, FT_UInt *previous, FT_Vector *pen, FT_Bool vertical,
                          FT_Matrix *rotation, FT_Vector *bearing, FT_Int halign, FT_GlyphSlot *glyph_slot_ptr)
{
  FT_Error error;
  FT_UInt glyph_index;

  glyph_index = FT_Get_Char_Index(face, codepoint);
  if (FT_HAS_KERNING(face) && !FT_IS_FIXED_WIDTH(face) && *previous && !vertical && glyph_index)
    {
      FT_Vector delta;
      FT_Get_Kerning(face, *previous, glyph_index, FT_KERNING_UNFITTED, &delta);
      FT_Vector_Transform(&delta, rotation);
      pen->x += delta.x;
      pen->y += delta.y;
    }
  *previous = glyph_index;

  if (!glyph_index)
    {
      unsigned int i;
      for (i = 0; i < NUM_FALLBACK_FACES; i++)
        {
          if (!fallback_font_faces[i])
            {
              continue;
            }
          glyph_index = FT_Get_Char_Index(fallback_font_faces[i], codepoint);
          if (glyph_index != 0)
            {
              face = fallback_font_faces[i];
              break;
            }
        }
    }

  if (!glyph_index)
    {
      gks_perror("glyph missing from current font: %d", codepoint);
    }
  error = FT_Load_Glyph(face, glyph_index, vertical ? FT_LOAD_VERTICAL_LAYOUT : FT_LOAD_DEFAULT);
  if (error)
    {
      gks_perror("glyph could not be loaded: %d", codepoint);
      return 1;
    }
  *glyph_slot_ptr = face->glyph;

  error = FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL);
  if (error)
    {
      gks_perror("glyph could not be rendered: %c", codepoint);
      return 1;
    }

  bearing->x = FT_IS_FIXED_WIDTH(face) ? 0 : face->glyph->metrics.horiBearingX;
  bearing->y = 0;
  if (vertical)
    {
      if (halign == GKS_K_TEXT_HALIGN_RIGHT)
        {
          bearing->x += face->glyph->metrics.width;
        }
      else if (halign == GKS_K_TEXT_HALIGN_CENTER)
        {
          bearing->x += face->glyph->metrics.width / 2;
        }
      if (bearing->x != 0) FT_Vector_Transform(bearing, rotation);
      bearing->x = 64 * face->glyph->bitmap_left - bearing->x;
      bearing->y = 64 * face->glyph->bitmap_top - bearing->y;
    }
  else
    {
      if (bearing->x != 0) FT_Vector_Transform(bearing, rotation);
      if (!is_combining_mark(codepoint)) /* the bearing of a mark is its position relative to the base character */
        {
          pen->x += gks_ft_bearing_x_direction * bearing->x;
          pen->y -= bearing->y;
        }
      bearing->x = 64 * face->glyph->bitmap_left;
      bearing->y = 64 * face->glyph->bitmap_top;
    }
  return 0;
}


static void symbol_to_unicode(FT_Bytes str, FT_UInt *unicode_string, int length)
{
  static int symbol2utf[256] = {
      0,    1,    2,    3,    4,    5,    6,    7,     8,    9,     10,   11,   12,   13,   14,   15,   16,   17,
      18,   18,   20,   21,   22,   23,   24,   25,    26,   27,    28,   29,   30,   31,   32,   33,   8704, 35,
      8707, 37,   38,   8715, 40,   41,   42,   43,    44,   45,    46,   47,   48,   49,   50,   51,   52,   53,
      54,   55,   56,   57,   58,   59,   60,   61,    62,   63,    8773, 913,  914,  935,  916,  917,  934,  915,
      919,  921,  977,  922,  923,  924,  925,  927,   928,  920,   929,  931,  932,  933,  962,  937,  926,  936,
      918,  91,   8756, 93,   8869, 95,   8254, 945,   946,  967,   948,  949,  966,  947,  951,  953,  981,  954,
      955,  956,  957,  959,  960,  952,  961,  963,   964,  965,   982,  969,  958,  968,  950,  123,  124,  125,
      126,  127,  128,  129,  130,  131,  132,  133,   134,  135,   136,  137,  138,  139,  140,  141,  142,  143,
      144,  145,  146,  147,  148,  149,  150,  151,   152,  153,   154,  155,  156,  157,  158,  159,  160,  978,
      8242, 8804, 8260, 8734, 402,  9827, 9830, 9829,  9824, 8596,  8592, 8593, 8594, 8595, 176,  177,  8243, 8805,
      215,  8733, 8706, 8226, 247,  8800, 8801, 8776,  8230, 9116,  9135, 8629, 8501, 8465, 8476, 8472, 8855, 8853,
      8709, 8745, 8746, 8835, 8839, 8836, 8834, 8838,  8712, 8713,  8736, 8711, 174,  169,  8482, 8719, 8730, 183,
      172,  8743, 8744, 8660, 8656, 8657, 8658, 8659,  9674, 12296, 174,  169,  8482, 8721, 9115, 9116, 9117, 9121,
      9116, 9123, 9127, 9128, 9129, 9116, 240,  12297, 8747, 9127,  9116, 9133, 9131, 9130, 9120, 9124, 9130, 9126,
      9131, 9132, 9133, 255};
  int i;

  for (i = 0; i < length; i++) unicode_string[i] = symbol2utf[str[i]];
}

/* set text string, converting UTF-8 into Unicode */
static void utf_to_unicode(FT_Bytes str, FT_UInt *unicode_string, FT_UInt *length)
{
  FT_UInt num_glyphs = 0;
  FT_UInt codepoint;
  FT_Byte following_bytes;
  FT_Byte offset;
  unsigned int i, j;

  for (i = 0; i < *length; i++)
    {
      if (str[i] < 128)
        {
          offset = 0;
          following_bytes = 0;
        }
      else if (str[i] < 128 + 64 + 32)
        {
          offset = 128 + 64;
          following_bytes = 1;
        }
      else if (str[i] < 128 + 64 + 32 + 16)
        {
          offset = 128 + 64 + 32;
          following_bytes = 2;
        }
      else if (str[i] < 128 + 64 + 32 + 16 + 8)
        {
          offset = 128 + 64 + 32 + 16;
          following_bytes = 3;
        }
      else
        {
          gks_perror("character ignored due to unicode error");
          continue;
        }
      codepoint = str[i] - offset;
      for (j = 0; j < following_bytes; j++)
        {
          codepoint = codepoint * 64;
          i++;
          if (str[i] < 128 || str[i] >= 128 + 64)
            {
              gks_perror("character ignored due to unicode error");
              continue;
            }
          codepoint += str[i] - 128;
        }
      unicode_string[num_glyphs] = codepoint;
      num_glyphs++;
    }
  unicode_string[num_glyphs] = '\0';

  *length = num_glyphs;
}

/*
 * Right-to-left text
 *
 * Arabic letters are joined by replacing them with their Unicode presentation forms, and the characters are brought
 * into visual order using the implicit rules of the Unicode Bidirectional Algorithm (UAX #9). Explicit embeddings and
 * isolates and OpenType features (GSUB / GPOS) are not supported.
 */

typedef enum
{
  BIDI_L,
  BIDI_R,
  BIDI_AL,
  BIDI_EN,
  BIDI_AN,
  BIDI_ES,
  BIDI_ET,
  BIDI_CS,
  BIDI_NSM,
  BIDI_WS,
  BIDI_ON
} bidi_class_t;

/* Letters and their presentation forms, which are stored in the order isolated, final, initial, medial. Letters with
 * two forms only join to the preceding letter, letters with one form do not join at all. */
static const struct
{
  unsigned short letter, isolated_form;
  unsigned char num_forms;
} arabic_letters[] = {
    {0x0621, 0xfe80, 1}, {0x0622, 0xfe81, 2}, {0x0623, 0xfe83, 2}, {0x0624, 0xfe85, 2}, {0x0625, 0xfe87, 2},
    {0x0626, 0xfe89, 4}, {0x0627, 0xfe8d, 2}, {0x0628, 0xfe8f, 4}, {0x0629, 0xfe93, 2}, {0x062a, 0xfe95, 4},
    {0x062b, 0xfe99, 4}, {0x062c, 0xfe9d, 4}, {0x062d, 0xfea1, 4}, {0x062e, 0xfea5, 4}, {0x062f, 0xfea9, 2},
    {0x0630, 0xfeab, 2}, {0x0631, 0xfead, 2}, {0x0632, 0xfeaf, 2}, {0x0633, 0xfeb1, 4}, {0x0634, 0xfeb5, 4},
    {0x0635, 0xfeb9, 4}, {0x0636, 0xfebd, 4}, {0x0637, 0xfec1, 4}, {0x0638, 0xfec5, 4}, {0x0639, 0xfec9, 4},
    {0x063a, 0xfecd, 4}, {0x0641, 0xfed1, 4}, {0x0642, 0xfed5, 4}, {0x0643, 0xfed9, 4}, {0x0644, 0xfedd, 4},
    {0x0645, 0xfee1, 4}, {0x0646, 0xfee5, 4}, {0x0647, 0xfee9, 4}, {0x0648, 0xfeed, 2}, {0x0649, 0xfeef, 2},
    {0x064a, 0xfef1, 4}, {0x0671, 0xfb50, 2}, {0x0677, 0xfbdd, 1}, {0x0679, 0xfb66, 4}, {0x067a, 0xfb5e, 4},
    {0x067b, 0xfb52, 4}, {0x067e, 0xfb56, 4}, {0x067f, 0xfb62, 4}, {0x0680, 0xfb5a, 4}, {0x0683, 0xfb76, 4},
    {0x0684, 0xfb72, 4}, {0x0686, 0xfb7a, 4}, {0x0687, 0xfb7e, 4}, {0x0688, 0xfb88, 2}, {0x068c, 0xfb84, 2},
    {0x068d, 0xfb82, 2}, {0x068e, 0xfb86, 2}, {0x0691, 0xfb8c, 2}, {0x0698, 0xfb8a, 2}, {0x06a4, 0xfb6a, 4},
    {0x06a6, 0xfb6e, 4}, {0x06a9, 0xfb8e, 4}, {0x06ad, 0xfbd3, 4}, {0x06af, 0xfb92, 4}, {0x06b1, 0xfb9a, 4},
    {0x06b3, 0xfb96, 4}, {0x06ba, 0xfb9e, 2}, {0x06bb, 0xfba0, 4}, {0x06be, 0xfbaa, 4}, {0x06c0, 0xfba4, 2},
    {0x06c1, 0xfba6, 4}, {0x06c5, 0xfbe0, 2}, {0x06c6, 0xfbd9, 2}, {0x06c7, 0xfbd7, 2}, {0x06c8, 0xfbdb, 2},
    {0x06c9, 0xfbe2, 2}, {0x06cb, 0xfbde, 2}, {0x06cc, 0xfbfc, 4}, {0x06d0, 0xfbe4, 4}, {0x06d2, 0xfbae, 2},
    {0x06d3, 0xfbb0, 2}};

static int in_ranges(FT_UInt c, const FT_UInt (*ranges)[2], size_t n)
{
  size_t i;

  for (i = 0; i < n; i++)
    {
      if (c >= ranges[i][0] && c <= ranges[i][1]) return 1;
    }
  return 0;
}

static int is_combining_mark(FT_UInt c)
{
  static const FT_UInt ranges[][2] = {
      {0x0300, 0x036f}, {0x0591, 0x05bd}, {0x05bf, 0x05bf}, {0x05c1, 0x05c2}, {0x05c4, 0x05c5}, {0x05c7, 0x05c7},
      {0x0610, 0x061a}, {0x064b, 0x065f}, {0x0670, 0x0670}, {0x06d6, 0x06dc}, {0x06df, 0x06e4}, {0x06e7, 0x06e8},
      {0x06ea, 0x06ed}, {0x0711, 0x0711}, {0x0730, 0x074a}, {0x07a6, 0x07b0}, {0x08d3, 0x08e1}, {0x08e3, 0x08ff},
      {0x20d0, 0x20f0}, {0xfb1e, 0xfb1e}, {0xfe00, 0xfe0f}, {0xfe20, 0xfe2f}};

  return in_ranges(c, ranges, sizeof(ranges) / sizeof(ranges[0]));
}

static int is_rtl_char(FT_UInt c)
{
  static const FT_UInt ranges[][2] = {{0x0590, 0x08ff}, {0x200f, 0x200f},   {0xfb1d, 0xfdff},
                                      {0xfe70, 0xfefc}, {0x10800, 0x10fff}, {0x1e800, 0x1efff}};

  return in_ranges(c, ranges, sizeof(ranges) / sizeof(ranges[0]));
}

/* invisible characters that only control joining and direction */
static int is_format_control(FT_UInt c)
{
  return c == 0x061c || (c >= 0x200c && c <= 0x200f) || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069);
}

static bidi_class_t bidi_class(FT_UInt c)
{
  static const FT_UInt arabic_numbers[][2] = {
      {0x0600, 0x0605}, {0x0660, 0x0669}, {0x066b, 0x066c}, {0x06dd, 0x06dd}, {0x08e2, 0x08e2}};
  static const FT_UInt arabic_neutrals[][2] = {
      {0x0606, 0x0607}, {0x060e, 0x060f}, {0x06de, 0x06de}, {0x06e9, 0x06e9}, {0xfd3e, 0xfd3f}};
  static const FT_UInt european_terminators[][2] = {{0x0023, 0x0025}, {0x00a2, 0x00a5}, {0x00b0, 0x00b1},
                                                    {0x0609, 0x060a}, {0x066a, 0x066a}, {0x2030, 0x2034},
                                                    {0x20a0, 0x20cf}, {0x2213, 0x2213}};
  static const FT_UInt european_numbers[][2] = {{0x0030, 0x0039}, {0x00b2, 0x00b3}, {0x00b9, 0x00b9}, {0x06f0, 0x06f9},
                                                {0x2070, 0x2070}, {0x2074, 0x2079}, {0x2080, 0x2089}};
  static const FT_UInt letters[][2] = {{0x0041, 0x005a}, {0x0061, 0x007a}, {0x00aa, 0x00aa},  {0x00b5, 0x00b5},
                                       {0x00ba, 0x00ba}, {0x00c0, 0x00d6}, {0x00d8, 0x00f6},  {0x00f8, 0x1fff},
                                       {0x200e, 0x200e}, {0x2071, 0x2071}, {0x207f, 0x207f},  {0x2090, 0x209c},
                                       {0x2c00, 0x2dff}, {0x3005, 0x3007}, {0x3021, 0x1ffff}, {0x20000, 0x10ffff}};

  if (is_combining_mark(c)) return BIDI_NSM;
  if (in_ranges(c, european_numbers, sizeof(european_numbers) / sizeof(european_numbers[0]))) return BIDI_EN;
  if (in_ranges(c, arabic_numbers, sizeof(arabic_numbers) / sizeof(arabic_numbers[0]))) return BIDI_AN;
  if (in_ranges(c, european_terminators, sizeof(european_terminators) / sizeof(european_terminators[0])))
    return BIDI_ET;
  if (in_ranges(c, arabic_neutrals, sizeof(arabic_neutrals) / sizeof(arabic_neutrals[0]))) return BIDI_ON;
  if (c == '+' || c == '-' || c == 0x207a || c == 0x207b || c == 0x208a || c == 0x208b || c == 0x2212 || c == 0xfb29)
    return BIDI_ES;
  if (c == ',' || c == '.' || c == '/' || c == ':' || c == 0x00a0 || c == 0x060c || c == 0x202f || c == 0x2044)
    return BIDI_CS;
  if (c == ' ' || (c >= '\t' && c <= '\r') || (c >= 0x2000 && c <= 0x200a) || c == 0x3000) return BIDI_WS;
  if (is_rtl_char(c))
    {
      return (c >= 0x0600 && c <= 0x07bf) || (c >= 0x0860 && c <= 0x08ff) || (c >= 0xfb50 && c <= 0xfefc) ? BIDI_AL
                                                                                                          : BIDI_R;
    }
  return in_ranges(c, letters, sizeof(letters) / sizeof(letters[0])) ? BIDI_L : BIDI_ON;
}

static int has_glyph(FT_Face face, FT_UInt codepoint)
{
  unsigned int i;

  if (FT_Get_Char_Index(face, codepoint)) return 1;
  for (i = 0; i < NUM_FALLBACK_FACES; i++)
    {
      if (fallback_font_faces[i] && FT_Get_Char_Index(fallback_font_faces[i], codepoint)) return 1;
    }
  return 0;
}

static int find_arabic_letter(FT_UInt c)
{
  int i;

  for (i = 0; i < (int)(sizeof(arabic_letters) / sizeof(arabic_letters[0])); i++)
    {
      if (arabic_letters[i].letter == c) return i;
    }
  return -1;
}

static int joins_next(FT_UInt c)
{
  int i = find_arabic_letter(c);
  return c == 0x0640 || c == 0x200d || (i >= 0 && arabic_letters[i].num_forms == 4);
}

static int joins_previous(FT_UInt c)
{
  int i = find_arabic_letter(c);
  return c == 0x0640 || c == 0x200d || (i >= 0 && arabic_letters[i].num_forms >= 2);
}

/* replace Arabic letters (in logical order) with the presentation forms for their context */
static void join_arabic_letters(FT_Face face, FT_UInt *str, FT_UInt *length)
{
  static const FT_UInt lam_alef[][2] = {{0x0622, 0xfef5}, {0x0623, 0xfef7}, {0x0625, 0xfef9}, {0x0627, 0xfefb}};
  FT_UInt i, j, k, n = 0, form;
  FT_UInt previous = 0; /* original code of the previous character that is not a combining mark */
  int letter, join_prev, join_next;

  for (i = 0; i < *length; i++)
    {
      FT_UInt c = str[i];

      if (is_combining_mark(c))
        {
          str[n++] = c;
          continue;
        }
      letter = find_arabic_letter(c);
      form = c;
      if (letter >= 0)
        {
          join_prev = arabic_letters[letter].num_forms >= 2 && joins_next(previous);
          if (c == 0x0644 && i + 1 < *length)
            {
              for (k = 0; k < sizeof(lam_alef) / sizeof(lam_alef[0]); k++)
                {
                  if (str[i + 1] == lam_alef[k][0] && has_glyph(face, lam_alef[k][1] + join_prev))
                    {
                      form = lam_alef[k][1] + join_prev;
                      c = str[++i];
                      break;
                    }
                }
            }
          if (form == c)
            {
              for (j = i + 1; j < *length && is_combining_mark(str[j]); j++);
              join_next = arabic_letters[letter].num_forms == 4 && j < *length && joins_previous(str[j]);
              form = arabic_letters[letter].isolated_form + (join_next ? 2 : 0) + (join_prev ? 1 : 0);
              if (!has_glyph(face, form)) form = c;
            }
        }
      previous = c;
      str[n++] = form;
    }
  str[n] = 0;
  *length = n;
}

static FT_UInt mirrored_char(FT_UInt c)
{
  static const FT_UInt pairs[][2] = {{'(', ')'},       {'<', '>'},       {'[', ']'},       {'{', '}'},
                                     {0x00ab, 0x00bb}, {0x2039, 0x203a}, {0x2264, 0x2265}, {0x27e8, 0x27e9}};
  size_t i;

  for (i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++)
    {
      if (c == pairs[i][0]) return pairs[i][1];
      if (c == pairs[i][1]) return pairs[i][0];
    }
  return c;
}

/* N0: both brackets of a pair get the same direction, depending on the text inside and before them */
static void resolve_brackets(const FT_UInt *str, bidi_class_t *cls, int n, bidi_class_t base)
{
  int *stack = (int *)gks_malloc(n * sizeof(int));   /* positions of open brackets */
  int *closing = (int *)gks_malloc(n * sizeof(int)); /* position of the matching closing bracket or -1 */
  bidi_class_t direction, dir;
  int i, k, m, depth = 0, found_base, found_other;

  for (i = 0; i < n; i++)
    {
      closing[i] = -1;
      if (cls[i] != BIDI_ON) continue;
      if (str[i] == '(' || str[i] == '[' || str[i] == '{' || str[i] == 0x27e8)
        {
          stack[depth++] = i;
        }
      else if (str[i] == ')' || str[i] == ']' || str[i] == '}' || str[i] == 0x27e9)
        {
          for (k = depth - 1; k >= 0 && mirrored_char(str[stack[k]]) != str[i]; k--);
          if (k >= 0)
            {
              closing[stack[k]] = i;
              depth = k;
            }
        }
    }

  for (i = 0; i < n; i++)
    {
      if (closing[i] < 0) continue;

      found_base = found_other = 0;
      for (k = i + 1; k < closing[i]; k++)
        {
          if (cls[k] == BIDI_ON) continue;
          dir = cls[k] == BIDI_L ? BIDI_L : BIDI_R;
          if (dir == base)
            found_base = 1;
          else
            found_other = 1;
        }
      if (!found_base && !found_other) continue;

      direction = base;
      if (!found_base)
        {
          for (k = i - 1; k >= 0 && cls[k] == BIDI_ON; k--);
          if (k >= 0) direction = cls[k] == BIDI_L ? BIDI_L : BIDI_R;
        }
      for (m = 0; m < 2; m++)
        {
          k = m == 0 ? i : closing[i];
          cls[k] = direction;
          /* combining marks follow their bracket */
          for (k++; k < n && is_combining_mark(str[k]); k++) cls[k] = direction;
        }
    }

  gks_free(stack);
  gks_free(closing);
}

/* bring characters from logical into visual (left to right) order */
static void reorder_bidi_text(FT_UInt *str, int n)
{
  bidi_class_t *cls = (bidi_class_t *)gks_malloc(n * sizeof(bidi_class_t));
  int *level = (int *)gks_malloc(n * sizeof(int));
  bidi_class_t base = BIDI_L, last, before, after;
  int i, j, k, base_level, max_level = 0;

  for (i = 0; i < n; i++) cls[i] = bidi_class(str[i]);

  /* P2, P3: the first strong character determines the direction of the text */
  for (i = 0; i < n; i++)
    {
      if (cls[i] == BIDI_L || cls[i] == BIDI_R || cls[i] == BIDI_AL)
        {
          base = cls[i] == BIDI_L ? BIDI_L : BIDI_R;
          break;
        }
    }
  base_level = base == BIDI_R ? 1 : 0;

  /* W1: combining marks take the class of the preceding character */
  for (i = 0; i < n; i++)
    {
      if (cls[i] == BIDI_NSM) cls[i] = i > 0 ? cls[i - 1] : base;
    }
  /* W2, W3 */
  for (i = 0, last = base; i < n; i++)
    {
      if (cls[i] == BIDI_L || cls[i] == BIDI_R || cls[i] == BIDI_AL) last = cls[i];
      if (cls[i] == BIDI_EN && last == BIDI_AL) cls[i] = BIDI_AN;
      if (cls[i] == BIDI_AL) cls[i] = BIDI_R;
    }
  /* W4: a single separator between two numbers */
  for (i = 1; i < n - 1; i++)
    {
      if ((cls[i] == BIDI_ES || cls[i] == BIDI_CS) && cls[i - 1] == BIDI_EN && cls[i + 1] == BIDI_EN) cls[i] = BIDI_EN;
      if (cls[i] == BIDI_CS && cls[i - 1] == BIDI_AN && cls[i + 1] == BIDI_AN) cls[i] = BIDI_AN;
    }
  /* W5, W6: terminators next to a number belong to it, other separators and terminators are neutral */
  for (i = 0; i < n; i = j)
    {
      for (j = i; j < n && cls[j] == BIDI_ET; j++);
      if (j > i)
        {
          int is_number = (i > 0 && cls[i - 1] == BIDI_EN) || (j < n && cls[j] == BIDI_EN);
          for (k = i; k < j; k++) cls[k] = is_number ? BIDI_EN : BIDI_ON;
        }
      else
        {
          j++;
        }
    }
  /* W7 */
  for (i = 0, last = base; i < n; i++)
    {
      if (cls[i] == BIDI_ES || cls[i] == BIDI_CS || cls[i] == BIDI_WS) cls[i] = BIDI_ON;
      if (cls[i] == BIDI_L || cls[i] == BIDI_R) last = cls[i];
      if (cls[i] == BIDI_EN && last == BIDI_L) cls[i] = BIDI_L;
    }
  resolve_brackets(str, cls, n, base);
  /* N1, N2: neutrals take the direction of the surrounding text if it is the same on both sides */
  for (i = 0; i < n; i = j)
    {
      for (j = i; j < n && cls[j] == BIDI_ON; j++);
      if (j > i)
        {
          before = i == 0 ? base : (cls[i - 1] == BIDI_L ? BIDI_L : BIDI_R);
          after = j == n ? base : (cls[j] == BIDI_L ? BIDI_L : BIDI_R);
          for (k = i; k < j; k++) cls[k] = before == after ? before : base;
        }
      else
        {
          j++;
        }
    }
  /* I1, I2 */
  for (i = 0; i < n; i++)
    {
      if (base_level == 0)
        level[i] = cls[i] == BIDI_L ? 0 : (cls[i] == BIDI_R ? 1 : 2);
      else
        level[i] = cls[i] == BIDI_R ? 1 : 2;
    }
  /* L1: trailing white space */
  for (i = n - 1; i >= 0 && (bidi_class(str[i]) == BIDI_WS || is_format_control(str[i])); i--) level[i] = base_level;

  /* L4, L2 */
  for (i = 0; i < n; i++)
    {
      if (level[i] % 2 == 1) str[i] = mirrored_char(str[i]);
      if (level[i] > max_level) max_level = level[i];
    }
  for (; max_level > 0; max_level--)
    {
      for (i = 0; i < n; i = j)
        {
          for (j = i; j < n && level[j] >= max_level; j++);
          for (k = 0; k < (j - i) / 2; k++)
            {
              FT_UInt tmp = str[i + k];
              int tmp_level = level[i + k];
              str[i + k] = str[j - 1 - k];
              str[j - 1 - k] = tmp;
              level[i + k] = level[j - 1 - k];
              level[j - 1 - k] = tmp_level;
            }
          if (j == i) j++;
        }
    }

  gks_free(cls);
  gks_free(level);
}

/* prepare text containing right-to-left characters for drawing, other text is left unchanged */
static void layout_rtl_text(FT_Face face, FT_UInt *str, FT_UInt *length, int reorder)
{
  FT_UInt i, n;

  for (i = 0; i < *length && !is_rtl_char(str[i]); i++);
  if (i == *length) return;

  join_arabic_letters(face, str, length);
  if (reorder) reorder_bidi_text(str, *length);

  for (i = 0, n = 0; i < *length; i++)
    {
      if (!is_format_control(str[i])) str[n++] = str[i];
    }
  str[n] = 0;
  *length = n;
}

int gks_ft_init(void)
{
  FT_Error error;
  if (init) return 0;
  error = FT_Init_FreeType(&library);
  if (error)
    {
      gks_perror("could not initialize freetype library");
      return error;
    }
  init = 1;

  gks_ft_init_fallback_faces();
  return error;
}

/* deallocate memory */
void gks_ft_terminate(void)
{
  if (init)
    {
      ft_close_all_fonts();
      FT_Done_FreeType(library);
    }
  init = 0;
}

static int gks_ft_convert_textfont(int textfont)
{
  textfont = abs(textfont);
  if (textfont >= 201 && textfont <= 234)
    {
      textfont -= 200;
    }
  else if (textfont >= 101 && textfont <= 131)
    {
      textfont -= 100;
    }
  else if (textfont > 1 && textfont <= 32)
    {
      textfont = map[textfont - 1];
    }
  else if (textfont >= 300 && textfont < 300 + MAX_NUM_USER_FONTS)
    {
      /* user-defined font */
      return textfont - 300;
    }
  else
    {
      textfont = 9;
    }
  textfont = textfont - 1;
  return textfont;
}

static ft_path_char_t *gks_ft_get_font_path(const char *font_name, const char *font_file_extension)
{
#ifdef _WIN32
  ft_path_char_t prefix[MAXPATHLEN];
  ft_path_char_t *font_path;
  size_t len;

  if (!GetEnvironmentVariableW(L"GKS_FONTPATH", prefix, MAXPATHLEN))
    {
      if (!GetEnvironmentVariableW(L"GRDIR", prefix, MAXPATHLEN))
        {
          MultiByteToWideChar(CP_UTF8, 0, GRDIR, -1, prefix, MAXPATHLEN);
        }
    }
  StringCbLengthW(prefix, MAXPATHLEN, &len);
  len += 2 * (7 + strlen(font_name) + strlen(font_file_extension) + 1);
  font_path = (ft_path_char_t *)gks_malloc(len * sizeof(ft_path_char_t));
  StringCbPrintfW(font_path, len * sizeof(ft_path_char_t), L"%lS\\FONTS\\%S%S", prefix, font_name, font_file_extension);
#else
  const char *prefix;
  char *font_path;

  prefix = gks_getenv("GKS_FONTPATH");
  if (prefix == NULL)
    {
      prefix = gks_getenv("GRDIR");
    }
  if (prefix == NULL)
    {
      prefix = GRDIR;
    }

  font_path = (char *)gks_malloc(strlen(prefix) + 7 + strlen(font_name) + strlen(font_file_extension) + 1);
  strcpy(font_path, prefix);
  strcat(font_path, "/fonts/");
  strcat(font_path, font_name);
  strcat(font_path, font_file_extension);
#endif
  return font_path;
}

static void gks_ft_init_fallback_faces(void)
{
  FT_Error error;
  unsigned int i;
  for (i = 0; i < NUM_FALLBACK_FACES; i++)
    {
      if (!init) gks_ft_init();

      if (fallback_font_faces[i] == NULL)
        {
          if (fallback_font_list[i] == NULL)
            {
              /* fallback font reuses an existing, regular font face */
              fallback_font_faces[i] = gks_ft_get_face(fallback_font_reference_list[i]);
            }
          else
            {
              ft_path_char_t *file = gks_ft_get_font_path(fallback_font_list[i], "");
              size_t size = ft_open_font(file);
              if (!size)
                {
#ifdef _WIN32
                  gks_perror("failed to open font file: %ls", file);
#else
                  gks_perror("failed to open font file: %s", file);
#endif
                }
              error = FT_New_Memory_Face(library, ft_font_file_pointer[ft_num_font_files - 1], size, 0,
                                         &fallback_font_faces[i]);
              gks_free(file);
              if (error == FT_Err_Unknown_File_Format)
                {
#ifdef _WIN32
                  gks_perror("unknown file format: %ls", file);
#else
                  gks_perror("unknown file format: %s", file);
#endif
                  fallback_font_faces[i] = NULL;
                }
              else if (error)
                {
#ifdef _WIN32
                  gks_perror("could not open font file: %ls", file);
#else
                  gks_perror("could not open font file: %s", file);
#endif
                  fallback_font_faces[i] = NULL;
                }
            }
        }
    }
}

int gks_ft_load_user_font(char *font, int ignore_file_not_found)
{
  static int user_font_index = 300;
  ft_path_char_t abspath[MAXPATHLEN] = {0};
  FT_Error error;
  FT_Face face;
  int textfont;
  size_t file_size;
#ifdef _WIN32
  ft_path_char_t _font[MAXPATHLEN];
  MultiByteToWideChar(CP_UTF8, MB_COMPOSITE, font, -1, _font, MAXPATHLEN);
#else
  char *_font = font;
#endif

  if (!init) gks_ft_init();
  if (strlen(font) > MAXPATHLEN - 1)
    {
      gks_perror("file name too long: %s", font);
      return -1;
    }
  isSymbolFont = strstr(font, "Symbol") != NULL;

  if (!ft_is_absolute_path(_font))
    {
      if (ft_find_font(_font, abspath))
        {
#ifdef _WIN32
          StringCbCopyW(_font, MAXPATHLEN, abspath);
#else
          _font = abspath;
#endif
        }
      else
        {
          if (!ignore_file_not_found) gks_perror("could not find font %s", font);
          return -1;
        }
    }
  textfont = gks_ft_convert_textfont(user_font_index);
  if (textfont >= MAX_NUM_USER_FONTS)
    {
      gks_perror("reached maximum number of user defined fonts (%d)", MAX_NUM_USER_FONTS);
      return -1;
    }

  file_size = ft_open_font(_font);
  if (!file_size)
    {
      gks_perror("failed to open font file: %s", font);
      return -1;
    }
  error = FT_New_Memory_Face(library, ft_font_file_pointer[ft_num_font_files - 1], file_size, 0, &face);
  if (error == FT_Err_Unknown_File_Format)
    {
      gks_perror("unknown file format: %s", font);
      return -1;
    }
  else if (error)
    {
      gks_perror("could not open font file: %s", font);
      return -1;
    }

  strcpy(gks_font_list_user_defined[textfont], font);
  font_face_cache_user_defined[textfont] = face;
  return user_font_index++;
}

void *gks_ft_get_face(int textfont)
{
  FT_Error error;
  FT_Face face;
  const FT_String *font;
  int user_defined, use_ttf = (textfont >= 200), original_textfont;
  const FT_String **font_list = use_ttf ? gks_font_list_ttf : gks_font_list_pfb;
  FT_Face *font_face_cache = use_ttf ? font_face_cache_ttf : font_face_cache_pfb;

  if (!init) gks_ft_init();
  user_defined = (textfont >= 300 && textfont < 300 + MAX_NUM_USER_FONTS);
  original_textfont = textfont;
  textfont = gks_ft_convert_textfont(textfont);

  if (user_defined)
    {
      if (font_face_cache_user_defined[textfont] != NULL)
        {
          return (void *)font_face_cache_user_defined[textfont];
        }
      else
        {
          gks_perror("Missing font: %d\n", original_textfont);
          return NULL;
        }
    }

  font = font_list[textfont];

  if (font == NULL)
    {
      gks_perror("Missing font: %d\n", original_textfont);
      return NULL;
    }

  if (font_face_cache[textfont] == NULL)
    {
      ft_path_char_t *file = gks_ft_get_font_path(font, (use_ttf ? ".ttf" : ".pfb"));
      size_t size = ft_open_font(file);
      if (!size)
        {
#ifdef _WIN32
          gks_perror("failed to open font file: %ls", file);
#else
          gks_perror("failed to open font file: %s", file);
#endif
          return NULL;
        }
      error = FT_New_Memory_Face(library, ft_font_file_pointer[ft_num_font_files - 1], size, 0, &face);
      if (error == FT_Err_Unknown_File_Format)
        {
#ifdef _WIN32
          gks_perror("unknown file format: %ls", file);
#else
          gks_perror("unknown file format: %s", file);
#endif
          return NULL;
        }
      else if (error)
        {
#ifdef _WIN32
          gks_perror("could not open font file: %ls", file);
#else
          gks_perror("could not open font file: %s", file);
#endif
          return NULL;
        }
      gks_free(file);
      if (strcmp(FT_Get_X11_Font_Format(face), "Type 1") == 0)
        {
          FT_Open_Args args;
          file = gks_ft_get_font_path(font, ".afm");
          size = ft_open_font(file);
          if (!size)
            {
#ifdef _WIN32
              gks_perror("failed to open afm file: %ls", font);
#else
              gks_perror("failed to open afm file: %s", font);
#endif
              return NULL;
            }
          args.flags = FT_OPEN_MEMORY;
          args.memory_base = ft_font_file_pointer[ft_num_font_files - 1];
          args.memory_size = size;
          FT_Attach_Stream(face, &args);
          gks_free(file);
        }
      font_face_cache[textfont] = face;
    }
  else
    {
      face = font_face_cache[textfont];
    }
  return (void *)face;
}


int gks_ft_get_metrics(int font, double fontsize, unsigned int codepoint, unsigned int dpi, double *width,
                       double *height, double *depth, double *advance, double *bearing, double *xmin, double *xmax,
                       double *ymin, double *ymax)
{
  FT_Face face;
  FT_Error error;
  FT_UInt glyph_index;
  FT_Glyph newglyph;
  FT_BBox cbox;
  int hinting_factor = 8;
  int i;

  gks_ft_init();

  for (i = -1; i < (int)NUM_FALLBACK_FACES; i++)
    {
      if (i < 0)
        {
          face = (FT_Face)gks_ft_get_face(font);
        }
      else
        {
          face = fallback_font_faces[i];
        }
      if (!face)
        {
          continue;
        }
      error = FT_Set_Char_Size(face, (long)(fontsize * 64), 0, (dpi * hinting_factor), dpi);
      if (error)
        {
          continue;
        }

      FT_Set_Transform(face, NULL, NULL);

      glyph_index = FT_Get_Char_Index(face, codepoint);
      if (!glyph_index)
        {
          continue;
        }
      error = FT_Load_Glyph(face, glyph_index, 2);

      if (error)
        {
          continue;
        }
      error = FT_Get_Glyph(face->glyph, &newglyph);
      if (error)
        {
          continue;
        }
      if (width)
        {
          *width = face->glyph->metrics.width / hinting_factor / 64.0;
        }
      if (height)
        {
          *height = face->glyph->metrics.horiBearingY / 64.0;
        }
      if (depth)
        {
          *depth = face->glyph->metrics.height / 64.0 - *height;
        }
      if (advance)
        {
          *advance = face->glyph->linearHoriAdvance / hinting_factor / 65536.0;
        }
      if (bearing)
        {
          *bearing = face->glyph->metrics.horiBearingX / hinting_factor / 64.0;
        }

      FT_Glyph_Get_CBox(newglyph, FT_GLYPH_BBOX_SUBPIXELS, &cbox);
      if (xmin)
        {
          *xmin = cbox.xMin / 64.0 / hinting_factor;
        }
      if (xmax)
        {
          *xmax = cbox.xMax / 64.0 / hinting_factor;
        }
      if (ymin)
        {
          *ymin = cbox.yMin / 64.0;
        }
      if (ymax)
        {
          *ymax = cbox.yMax / 64.0;
        }
      FT_Done_Glyph(newglyph);
      return 1;
    }
  return 0;
}

double gks_ft_get_kerning(int font, double fontsize, unsigned int dpi, unsigned int first_codepoint,
                          unsigned int second_codepoint)
{
  FT_Face face;
  FT_Error error;
  int hinting_factor = 8;
  int i;
  FT_UInt first_glyph_index;
  FT_UInt second_glyph_index;
  FT_Vector kerning;

  gks_ft_init();

  for (i = -1; i < (int)NUM_FALLBACK_FACES; i++)
    {
      if (i < 0)
        {
          face = (FT_Face)gks_ft_get_face(font);
        }
      else
        {
          face = fallback_font_faces[i];
        }
      if (!face)
        {
          continue;
        }
      error = FT_Set_Char_Size(face, (long)(fontsize * 64), 0, (dpi * hinting_factor), dpi);
      if (error)
        {
          continue;
        }

      FT_Set_Transform(face, NULL, NULL);

      first_glyph_index = FT_Get_Char_Index(face, first_codepoint);
      if (!first_glyph_index)
        {
          continue;
        }

      second_glyph_index = FT_Get_Char_Index(face, second_codepoint);
      if (!second_glyph_index)
        {
          return 0.0;
        }
      FT_Get_Kerning(face, first_glyph_index, second_glyph_index, FT_KERNING_DEFAULT, &kerning);
      return kerning.x / 64.0 / hinting_factor;
    }
  return 0.0;
}


unsigned char *gks_ft_get_bitmap(int *x, int *y, int *width, int *height, gks_state_list_t *gkss, const char *text,
                                 int length)
{
  FT_Face face;                /* font face */
  FT_GlyphSlot glyph_slot;     /* glyph slot (might be in a fallback face) */
  FT_Vector pen;               /* glyph position */
  FT_BBox bb;                  /* bounding box */
  FT_Vector bearing;           /* individual glyph translation */
  FT_UInt previous;            /* previous glyph index */
  FT_Vector spacing;           /* amount of additional space between glyphs */
  FT_ULong textheight;         /* textheight in FreeType convention */
  FT_Error error;              /* error code */
  FT_Matrix rotation;          /* text rotation matrix */
  FT_UInt size;                /* number of pixels of the bitmap */
  FT_UInt *unicode_string;     /* unicode text string */
  FT_Int halign, valign;       /* alignment */
  FT_Byte *mono_bitmap = NULL; /* target for rendered text */
  FT_UInt num_glyphs;          /* number of glyphs */
  FT_Vector anchor;
  FT_Vector up;
  FT_Bitmap ftbitmap;
  FT_UInt codepoint;
  int textfont, dx, dy, value, pos_x, pos_y;
  unsigned int i, j, k;
  const int direction = (gkss->txp <= 3 && gkss->txp >= 0 ? gkss->txp : 0);
  const FT_Bool vertical = (direction == GKS_K_TEXT_PATH_DOWN || direction == GKS_K_TEXT_PATH_UP);

  if (!init) gks_ft_init();

  halign = gkss->txal[0];
  if (halign < 0 || halign > 3)
    {
      gks_perror("Invalid horizontal alignment");
      halign = GKS_K_TEXT_HALIGN_NORMAL;
    }
  if (halign == GKS_K_TEXT_HALIGN_NORMAL)
    {
      if (vertical)
        {
          halign = GKS_K_TEXT_HALIGN_CENTER;
        }
      else if (direction == GKS_K_TEXT_PATH_LEFT)
        {
          halign = GKS_K_TEXT_HALIGN_RIGHT;
        }
      else
        {
          halign = GKS_K_TEXT_HALIGN_LEFT;
        }
    }

  valign = gkss->txal[1];
  if (valign < 0 || valign > 5)
    {
      gks_perror("Invalid vertical alignment");
      valign = GKS_K_TEXT_VALIGN_NORMAL;
    }
  if (valign == GKS_K_TEXT_VALIGN_NORMAL)
    {
      valign = GKS_K_TEXT_VALIGN_BASE;
    }

  face = (FT_Face)gks_ft_get_face(gkss->txfont);
  if (!face)
    {
      return NULL;
    }
  textfont = gks_ft_convert_textfont(gkss->txfont);

  textheight = nint(gkss->chh * *width * 64 / caps[textfont]);
  error = FT_Set_Char_Size(face, nint(textheight * gkss->chxp), textheight, 72, 72);
  if (error) gks_perror("cannot set text height");
  for (i = 0; i < NUM_FALLBACK_FACES; i++)
    {
      if (!fallback_font_faces[i])
        {
          continue;
        }
      error = FT_Set_Char_Size(fallback_font_faces[i], nint(textheight * gkss->chxp), textheight, 72, 72);
      if (error) gks_perror("cannot set text height");
    }

  if (gkss->chup[0] != 0.0 || gkss->chup[1] != 0.0)
    {
      double s = -gkss->chup[0];
      double c = gkss->chup[1];
      double f = sqrt(s * s + c * c);
      s /= f;
      c /= f;
      rotation.xx = nint(c * 0x10000L);
      rotation.xy = nint(-s * 0x10000L);
      rotation.yx = nint(s * 0x10000L);
      rotation.yy = nint(c * 0x10000L);
      FT_Set_Transform(face, &rotation, NULL);
      for (i = 0; i < NUM_FALLBACK_FACES; i++)
        {
          if (!fallback_font_faces[i])
            {
              continue;
            }
          FT_Set_Transform(fallback_font_faces[i], &rotation, NULL);
        }
    }
  else
    {
      FT_Set_Transform(face, NULL, NULL);
      for (i = 0; i < NUM_FALLBACK_FACES; i++)
        {
          if (!fallback_font_faces[i])
            {
              continue;
            }
          FT_Set_Transform(fallback_font_faces[i], NULL, NULL);
        }
    }

  spacing.x = spacing.y = 0;
  if (gkss->chsp != 0.0)
    {
      error = FT_Load_Glyph(face, FT_Get_Char_Index(face, ' '), vertical ? FT_LOAD_VERTICAL_LAYOUT : FT_LOAD_DEFAULT);
      if (!error)
        {
          spacing.x = nint(face->glyph->advance.x * gkss->chsp);
          spacing.y = nint(face->glyph->advance.y * gkss->chsp);
        }
      else
        {
          gks_perror("cannot apply character spacing");
        }
    }

  num_glyphs = length;
  unicode_string = (FT_UInt *)gks_malloc((length + 1) * sizeof(FT_UInt));
  if (textfont + 1 == 13)
    {
      symbol_to_unicode((FT_Bytes)text, unicode_string, num_glyphs);
    }
  else
    {
      utf_to_unicode((FT_Bytes)text, unicode_string, &num_glyphs);
      layout_rtl_text(face, unicode_string, &num_glyphs, direction == GKS_K_TEXT_PATH_RIGHT);
    }

  if (direction == GKS_K_TEXT_PATH_LEFT)
    {
      for (i = 0; i < num_glyphs - 1 - i; i++)
        {
          int tmp = unicode_string[i];
          unicode_string[i] = unicode_string[num_glyphs - 1 - i];
          unicode_string[num_glyphs - 1 - i] = tmp;
        }
    }

  bb.xMin = bb.yMin = LONG_MAX;
  bb.xMax = bb.yMax = LONG_MIN;
  pen.x = 0;
  pen.y = 0;
  previous = 0;

  for (i = 0; i < num_glyphs; i++)
    {
      codepoint = unicode_string[i];

      error = set_glyph(face, codepoint, &previous, &pen, vertical, &rotation, &bearing, halign, &glyph_slot);
      if (error) continue;

      bb.xMin = ft_min(bb.xMin, pen.x + bearing.x);
      bb.xMax = ft_max(bb.xMax, pen.x + bearing.x + 64 * glyph_slot->bitmap.width);
      bb.yMin = ft_min(bb.yMin, pen.y + bearing.y - 64 * glyph_slot->bitmap.rows);
      bb.yMax = ft_max(bb.yMax, pen.y + bearing.y);

      if (direction == GKS_K_TEXT_PATH_DOWN)
        {
          pen.x -= glyph_slot->advance.x + spacing.x;
          pen.y -= glyph_slot->advance.y + spacing.y;
        }
      else
        {
          pen.x += glyph_slot->advance.x + spacing.x;
          pen.y += glyph_slot->advance.y + spacing.y;
        }
    }

  if (halign == GKS_K_TEXT_HALIGN_LEFT)
    {
      anchor.x = 0;
      anchor.y = 0;
    }
  else if (halign == GKS_K_TEXT_HALIGN_CENTER)
    {
      anchor.x = nint(pen.x * 0.5);
      anchor.y = nint(pen.y * 0.5);
    }
  else if (halign == GKS_K_TEXT_HALIGN_RIGHT)
    {
      anchor.x = pen.x;
      anchor.y = pen.y;
    }

  up.x = 0;
  up.y = nint(gkss->chh * *width * 64);
  FT_Vector_Transform(&up, &rotation);

  if (valign == GKS_K_TEXT_VALIGN_BOTTOM)
    {
      anchor.x += nint(-0.2 * up.x);
      anchor.y += nint(-0.2 * up.y);
    }
  else if (valign == GKS_K_TEXT_VALIGN_BASE)
    {
      anchor.x += 0;
      anchor.y += 0;
    }
  else if (valign == GKS_K_TEXT_VALIGN_HALF)
    {
      anchor.x += nint(0.5 * up.x);
      anchor.y += nint(0.5 * up.y);
    }
  else if (valign == GKS_K_TEXT_VALIGN_CAP)
    {
      anchor.x += nint(1.0 * up.x);
      anchor.y += nint(1.0 * up.y);
    }
  else if (valign == GKS_K_TEXT_VALIGN_TOP)
    {
      anchor.x += nint(1.2 * up.x);
      anchor.y += nint(1.2 * up.y);
    }

  *x += (bb.xMin - anchor.x) / 64.0;
  *y += (bb.yMin - anchor.y) / 64.0;

  *width = (int)((bb.xMax - bb.xMin) / 64);
  *height = (int)((bb.yMax - bb.yMin) / 64);
  if (bb.xMax <= bb.xMin || bb.yMax <= bb.yMin)
    {
      gks_perror("invalid bitmap size");
      gks_free(unicode_string);
      return NULL;
    }

  size = *width * *height;
  mono_bitmap = (FT_Byte *)gks_malloc(size);
  memset(mono_bitmap, 0, size);

  pen.x = 0;
  pen.y = 0;
  previous = 0;

  for (i = 0; i < num_glyphs; i++)
    {
      codepoint = unicode_string[i];

      bearing.x = bearing.y = 0;
      error = set_glyph(face, codepoint, &previous, &pen, vertical, &rotation, &bearing, halign, &glyph_slot);
      if (error) continue;

      pos_x = (pen.x + bearing.x - bb.xMin) / 64;
      pos_y = (-pen.y - bearing.y + bb.yMax) / 64;
      ftbitmap = glyph_slot->bitmap;
      for (j = 0; j < (unsigned int)ftbitmap.rows; j++)
        {
          for (k = 0; k < (unsigned int)ftbitmap.width; k++)
            {
              dx = k + pos_x;
              dy = j + pos_y;
              value = mono_bitmap[dy * *width + dx];
              value += ftbitmap.buffer[j * ftbitmap.pitch + k];
              if (value > 255)
                {
                  value = 255;
                }
              mono_bitmap[dy * *width + dx] = value;
            }
        }

      if (direction == GKS_K_TEXT_PATH_DOWN)
        {
          pen.x -= glyph_slot->advance.x + spacing.x;
          pen.y -= glyph_slot->advance.y + spacing.y;
        }
      else
        {
          pen.x += glyph_slot->advance.x + spacing.x;
          pen.y += glyph_slot->advance.y + spacing.y;
        }
    }
  gks_free(unicode_string);

  return mono_bitmap;
}

int *gks_ft_render(int *x, int *y, int *width, int *height, gks_state_list_t *gkss, const char *text, int length)
{
  FT_Byte *rgba_bitmap = NULL;
  double red, green, blue;
  int tmp, size, i, j;
  int color[4];
  unsigned char *mono_bitmap;

  mono_bitmap = gks_ft_get_bitmap(x, y, width, height, gkss, text, length);
  gks_inq_rgb(gkss->txcoli, &red, &green, &blue);
  color[0] = (int)(red * 255);
  color[1] = (int)(green * 255);
  color[2] = (int)(blue * 255);
  color[3] = (int)(gkss->alpha * 255);

  size = *width * *height;
  rgba_bitmap = (FT_Byte *)gks_malloc(4 * size);
  memset(rgba_bitmap, 0, 4 * size);
  for (i = 0; i < size; i++)
    {
      for (j = 0; j < 4; j++)
        {
          tmp = rgba_bitmap[4 * i + j] + color[j] * mono_bitmap[i] / 255;
          rgba_bitmap[4 * i + j] = (FT_Byte)ft_min(tmp, 255);
        }
    }

  gks_free(mono_bitmap);
  return (int *)rgba_bitmap;
}

static char *xrealloc(void *ptr, int size)
{
  char *result = (char *)realloc(ptr, size);
  if (!result)
    {
      gks_perror("out of virtual memory");
      abort();
    }
  return (result);
}

static void reallocate(unsigned int npoints)
{
  while (npoints >= maxpoints) maxpoints += POINT_INC;

  xpoint = (double *)xrealloc(xpoint, maxpoints * sizeof(double));
  ypoint = (double *)xrealloc(ypoint, maxpoints * sizeof(double));
  opcodes = (int *)xrealloc(opcodes, maxpoints * sizeof(int));
}

static void load_glyph(FT_Face face, FT_UInt code)
{
  FT_Error error;
  FT_UInt glyph_index = FT_Get_Char_Index(face, code);
  if (!glyph_index) gks_perror("glyph missing from current font: %d", code);
  error = FT_Load_Glyph(face, glyph_index, FT_LOAD_NO_SCALE | FT_LOAD_NO_BITMAP);
  if (error) gks_perror("could not load glyph: %d\n", glyph_index);
}

static void add_point(long x, long y)
{
  if (npoints >= maxpoints) reallocate(npoints);
  xpoint[npoints] = x * glyph_scale + pen_x;
  ypoint[npoints] = y * glyph_scale;
  npoints += 1;
}

static int move_to(const FT_Vector *to, void *user)
{
  GKS_UNUSED(user);
  add_point(to->x, to->y);
  opcodes[num_opcodes++] = (int)'M';
  return 0;
}

static int line_to(const FT_Vector *to, void *user)
{
  GKS_UNUSED(user);
  add_point(to->x, to->y);
  opcodes[num_opcodes++] = (int)'L';
  return 0;
}

static int conic_to(const FT_Vector *control, const FT_Vector *to, void *user)
{
  GKS_UNUSED(user);
  add_point(control->x, control->y);
  add_point(to->x, to->y);
  opcodes[num_opcodes++] = (int)'Q';
  return 0;
}

static int cubic_to(const FT_Vector *control1, const FT_Vector *control2, const FT_Vector *to, void *user)
{
  GKS_UNUSED(user);
  add_point(control1->x, control1->y);
  add_point(control2->x, control2->y);
  add_point(to->x, to->y);
  opcodes[num_opcodes++] = (int)'C';
  return 0;
}

static void get_outline(FT_Face face, FT_UInt charcode, FT_Bool first, FT_Bool last)
{
  FT_Outline_Funcs callbacks;
  FT_GlyphSlot slot;
  FT_Glyph_Metrics metrics;
  FT_Outline outline;
  FT_Error error;

  callbacks.move_to = move_to;
  callbacks.line_to = line_to;
  callbacks.conic_to = conic_to;
  callbacks.cubic_to = cubic_to;

  callbacks.shift = 0;
  callbacks.delta = 0;

  slot = face->glyph;
  outline = slot->outline;
  metrics = slot->metrics;

  if (first) pen_x -= metrics.horiBearingX * glyph_scale;

  error = FT_Outline_Decompose(&outline, &callbacks, NULL);
  if (error) gks_perror("could not extract the outline");

  if (num_opcodes > 0)
    {
      opcodes[num_opcodes++] = 'g'; /* use winding rule for fonts */
      opcodes[num_opcodes] = '\0';
    }

  if (last && charcode != 32)
    {
      /* Use bearingX + width for the last character so that right-aligned texts are aligned to the bounding box of the
       * last glyph. If the last character is a space use the horiAdvance instead as the width is 0. */
      pen_x += (metrics.horiBearingX + metrics.width) * glyph_scale;
    }
  else
    {
      pen_x += metrics.horiAdvance * glyph_scale;
    }
}

static long get_kerning(FT_Face face, FT_UInt left_glyph, FT_UInt right_glyph)
{
  FT_UInt left_glyph_index, right_glyph_index;
  FT_Vector delta;
  FT_Error error;

  left_glyph_index = FT_Get_Char_Index(face, left_glyph);
  right_glyph_index = FT_Get_Char_Index(face, right_glyph);
  error = FT_Get_Kerning(face, left_glyph_index, right_glyph_index, FT_KERNING_UNSCALED, &delta);
  if (error)
    {
      gks_perror("could not get kerning information for %d, %d", left_glyph_index, right_glyph_index);
      delta.x = 0;
    }

  return delta.x;
}

static double get_capheight(FT_Face face)
{
  TT_PCLT *pclt;
  FT_BBox bbox;
  FT_Error error;
  long capheight;

  if (!init) gks_ft_init();

  pclt = FT_Get_Sfnt_Table(face, ft_sfnt_pclt);
  if (pclt == NULL)
    {
      /* Font does not contain CapHeight information.
       * Use use the letter 'I' to determine the height of capital letters */
      load_glyph(face, 'I');
      error = FT_Outline_Get_BBox(&face->glyph->outline, &bbox);
      if (error)
        {
          capheight = face->size->metrics.height;
          fprintf(stderr, "Couldn't get bounding box: FT_Outline_Get_BBox() failed\n");
        }
      else
        capheight = bbox.yMax - bbox.yMin;
    }
  else
    capheight = pclt->CapHeight;

  return capheight;
}

/* load a glyph from the given face or, if it is missing there, from the first fallback face containing it;
 * returns the face the glyph was loaded from and sets `glyph_scale` accordingly */
static FT_Face load_glyph_with_fallback(FT_Face face, FT_UInt code)
{
  unsigned int i;

  glyph_scale = 1;
  if (!FT_Get_Char_Index(face, code))
    {
      for (i = 0; i < NUM_FALLBACK_FACES; i++)
        {
          FT_Face fallback_face = fallback_font_faces[i];
          if (fallback_face && FT_Get_Char_Index(fallback_face, code))
            {
              /* match the cap heights; must be done first, since `get_capheight` can overwrite the glyph slot */
              glyph_scale = get_capheight(face) / get_capheight(fallback_face);
              face = fallback_face;
              break;
            }
        }
    }
  load_glyph(face, code);

  return face;
}

static void process_glyphs(FT_Face face, double x, double y, char *text, double phi, gks_state_list_t *gkss,
                           void (*gdp)(int, double *, double *, int, int, int *), double *bBoxX, double *bBoxY)
{
  FT_UInt unicode_string[GKS_K_TEXT_MAX_SIZE * 4];
  FT_UInt length = strlen(text);
  unsigned int i, j;
  double xj, yj, cos_f, sin_f, shear_x, shear_y;
  double chh, height, theta;
  FT_Face glyph_face;
  int alh;

  if (!init) gks_ft_init();

  WC_to_NDC(x, y, gkss->cntnr, x, y);
  if (isSymbolFont)
    {
      symbol_to_unicode((FT_Bytes)text, unicode_string, length);
    }
  else
    {
      utf_to_unicode((FT_Bytes)text, unicode_string, &length);
      layout_rtl_text(face, unicode_string, &length, 1);
    }

  pen_x = 0;
  cos_f = cos(phi);
  sin_f = sin(phi);
  chh = gkss->chh;
  height = chh / get_capheight(face);
  theta = gkss->txslant * M_PI / 180.0;
  shear_x = cos(theta);
  shear_y = sin(theta);
  alh = gkss->txal[0];

  for (i = 0; i < length; i++)
    {
      glyph_face = load_glyph_with_fallback(face, unicode_string[i]);

      if (i > 0 && FT_HAS_KERNING(face) && !FT_IS_FIXED_WIDTH(face))
        pen_x += get_kerning(face, unicode_string[i - 1], unicode_string[i]);

      get_outline(glyph_face, unicode_string[i], i == 0, i == length - 1);

      if (npoints > 0 && bBoxX == NULL && bBoxY == NULL)
        {
          for (j = 0; j < npoints; j++)
            {
              xj = xpoint[j] * height;
              yj = ypoint[j] * height;
              xj = horiAdvance + shear_x * xj + shear_y * yj;
              yj = vertAdvance + shear_x * yj;
              xpoint[j] = x + cos_f * xj - sin_f * yj;
              ypoint[j] = y + sin_f * xj + cos_f * yj;
            }

          (*gdp)(npoints, xpoint, ypoint, GKS_K_GDP_DRAW_PATH, num_opcodes, opcodes);
        }

      npoints = 0;
      num_opcodes = 0;
    }

  if (bBoxX != NULL && bBoxY != NULL)
    {
      bBoxX[0] = bBoxX[3] = bBoxX[4] = bBoxX[7] = 0;
      bBoxX[1] = bBoxX[2] = bBoxX[5] = bBoxX[6] = height * pen_x;
      /* The vertical extents should actually be determined by the font information,
       * but these values are usually oversized. */
      bBoxY[0] = bBoxY[1] = -chh * 0.3; /* face->descender; */
      bBoxY[2] = bBoxY[3] = chh * 1.2;  /* face->ascender;  */
      bBoxY[4] = bBoxY[5] = 0;
      bBoxY[6] = bBoxY[7] = chh;

      if (alh == GKS_K_TEXT_HALIGN_LEFT)
        bBoxX[8] = bBoxX[1];
      else if (alh == GKS_K_TEXT_HALIGN_RIGHT)
        bBoxX[8] = 0;
      else
        bBoxX[8] = -horiAdvance;
      bBoxY[8] = -vertAdvance;

      for (j = 0; j <= 8; j++)
        {
          xj = horiAdvance + bBoxX[j];
          yj = vertAdvance + bBoxY[j];
          bBoxX[j] = x + cos_f * xj - sin_f * yj;
          bBoxY[j] = y + sin_f * xj + cos_f * yj;
          NDC_to_WC(bBoxX[j], bBoxY[j], gkss->cntnr, bBoxX[j], bBoxY[j]);
        }
    }
}

void gks_ft_text(double x, double y, char *text, gks_state_list_t *gkss,
                 void (*gdp)(int, double *, double *, int, int, int *))
{
  double bBoxX[9], bBoxY[9];
  double phi;
  int alh, alv;
  double chux, chuy;
  FT_Face face = (FT_Face)gks_ft_get_face(gkss->txfont);

  alh = gkss->txal[0];
  alv = gkss->txal[1];
  chux = gkss->chup[0];
  chuy = gkss->chup[1];

  process_glyphs(face, x, y, text, 0, gkss, gdp, bBoxX, bBoxY);
  switch (alh)
    {
    case GKS_K_TEXT_HALIGN_LEFT:
      horiAdvance = 0;
      break;
    case GKS_K_TEXT_HALIGN_CENTER:
      horiAdvance = -0.5 * (bBoxX[1] - bBoxX[0]);
      break;
    case GKS_K_TEXT_HALIGN_RIGHT:
      horiAdvance = -(bBoxX[1] - bBoxX[0]);
      break;
    default:
      horiAdvance = 0;
      break;
    }
  switch (alv)
    {
    case GKS_K_TEXT_VALIGN_TOP:
      vertAdvance = bBoxY[4] - bBoxY[2];
      break;
    case GKS_K_TEXT_VALIGN_CAP:
      vertAdvance = bBoxY[4] - bBoxY[6];
      break;
    case GKS_K_TEXT_VALIGN_HALF:
      vertAdvance = (bBoxY[4] - bBoxY[6]) * 0.5;
      break;
    case GKS_K_TEXT_VALIGN_BASE:
      vertAdvance = 0;
      break;
    case GKS_K_TEXT_VALIGN_BOTTOM:
      vertAdvance = bBoxY[4] - bBoxY[0];
      break;
    default:
      vertAdvance = 0;
    }

  phi = -atan2(chux, chuy); /* character up vector */
  process_glyphs(face, x, y, text, phi, gkss, gdp, NULL, NULL);
}

void gks_ft_inq_text_extent(double x, double y, char *text, gks_state_list_t *gkss,
                            void (*gdp)(int, double *, double *, int, int, int *), double *bBoxX, double *bBoxY)
{
  double phi;
  double chux, chuy;
  FT_Face face = (FT_Face)gks_ft_get_face(gkss->txfont);

  chux = gkss->chup[0];
  chuy = gkss->chup[1];

  phi = -atan2(chux, chuy); /* character up vector */
  process_glyphs(face, x, y, text, phi, gkss, gdp, bBoxX, bBoxY);
}

static void process_glyphs3d(FT_Face face, double x, double y, double z, char *text, int axis, double phi,
                             gks_state_list_t *gkss, double heightFactor, double *scaleFactors,
                             void (*gdp)(int, double *, double *, int, int, int *),
                             void (*wc3towc)(double *, double *, double *), double *bBoxX, double *bBoxY)
{
  FT_UInt unicode_string[GKS_K_TEXT_MAX_SIZE * 4];
  FT_UInt length = strlen(text);
  unsigned int i, j;
  double xj, yj, zj, cos_f, sin_f, shear_x, shear_y;
  double chh, height, theta;
  FT_Face glyph_face;

  if (!init) gks_ft_init();

  utf_to_unicode((FT_Bytes)text, unicode_string, &length);
  layout_rtl_text(face, unicode_string, &length, 1);

  pen_x = 0;
  cos_f = cos(phi);
  sin_f = sin(phi);
  chh = gkss->chh;
  chh /= heightFactor;
  height = chh / get_capheight(face);
  theta = gkss->txslant * M_PI / 180.0;
  shear_x = cos(theta);
  shear_y = sin(theta);

  for (i = 0; i < length; i++)
    {
      glyph_face = load_glyph_with_fallback(face, unicode_string[i]);

      if (i > 0 && FT_HAS_KERNING(face) && !FT_IS_FIXED_WIDTH(face))
        pen_x += get_kerning(face, unicode_string[i - 1], unicode_string[i]);

      get_outline(glyph_face, unicode_string[i], i == 0, i == length - 1);

      if (npoints > 0 && bBoxX == NULL && bBoxY == NULL)
        {
          for (j = 0; j < npoints; j++)
            {
              xj = xpoint[j] * height;
              yj = ypoint[j] * height;
              xj = horiAdvance + (axis < 0 ? -1 : 1) * (shear_x * xj + shear_y * yj);
              yj = vertAdvance + shear_x * yj;
              xpoint[j] = cos_f * xj - sin_f * yj;
              ypoint[j] = sin_f * xj + cos_f * yj;

              if (axis == 1 || axis == -1)
                {
                  xj = x - ypoint[j] / scaleFactors[0];
                  yj = y + xpoint[j] / scaleFactors[1];
                  zj = z;
                }
              else if (axis == 2 || axis == -2)
                {
                  xj = x + xpoint[j] / scaleFactors[0];
                  yj = y + ypoint[j] / scaleFactors[1];
                  zj = z;
                }
              else if (axis == 3 || axis == -3)
                {
                  xj = x;
                  yj = y + xpoint[j] / scaleFactors[1];
                  zj = z + ypoint[j] / scaleFactors[2];
                }
              else if (axis == 4 || axis == -4)
                {
                  xj = x + xpoint[j] / scaleFactors[0];
                  yj = y;
                  zj = z + ypoint[j] / scaleFactors[2];
                }

              (*wc3towc)(&xj, &yj, &zj);

              xpoint[j] = xj;
              ypoint[j] = yj;
            }

          (*gdp)(npoints, xpoint, ypoint, GKS_K_GDP_DRAW_PATH, num_opcodes, opcodes);
        }

      npoints = 0;
      num_opcodes = 0;
    }

  if (bBoxX != NULL && bBoxY != NULL)
    {
      bBoxX[0] = bBoxX[3] = bBoxX[4] = bBoxX[7] = 0;
      bBoxX[1] = bBoxX[2] = bBoxX[5] = bBoxX[6] = height * pen_x;
      /* The vertical extents should actually be determined by the font information,
       * but these values are usually oversized. */
      bBoxY[0] = bBoxY[1] = -chh * 0.3; /* face->descender; */
      bBoxY[2] = bBoxY[3] = chh * 1.2;  /* face->ascender;  */
      bBoxY[4] = bBoxY[5] = 0;
      bBoxY[6] = bBoxY[7] = chh;
      for (j = 8; j < 16; j++)
        {
          bBoxX[j] = bBoxX[j - 8];
          bBoxY[j] = bBoxY[j - 8];
        }

      for (j = 0; j < 16; j++)
        {
          xj = horiAdvance + (axis < 0 ? -1 : 1) * bBoxX[j];
          yj = vertAdvance + bBoxY[j];
          bBoxX[j] = cos_f * xj - sin_f * yj;
          bBoxY[j] = sin_f * xj + cos_f * yj;

          if (j >= 8)
            {
              if (axis == 1 || axis == -1)
                {
                  xj = x - bBoxY[j] / scaleFactors[0];
                  yj = y + bBoxX[j] / scaleFactors[1];
                  zj = z;
                }
              else if (axis == 2 || axis == -2)
                {
                  xj = x + bBoxX[j] / scaleFactors[0];
                  yj = y + bBoxY[j] / scaleFactors[1];
                  zj = z;
                }
              else if (axis == 3 || axis == -3)
                {
                  xj = x;
                  yj = y + bBoxX[j] / scaleFactors[1];
                  zj = z + bBoxY[j] / scaleFactors[2];
                }
              else if (axis == 4 || axis == -4)
                {
                  xj = x + bBoxX[j] / scaleFactors[0];
                  yj = y;
                  zj = z + bBoxY[j] / scaleFactors[2];
                }

              (*wc3towc)(&xj, &yj, &zj);

              bBoxX[j] = xj;
              bBoxY[j] = yj;
            }
          else
            {
              bBoxX[j] += x;
              bBoxY[j] += y;
            }
        }
    }
}

void gks_ft_text3d(double x, double y, double z, char *text, int axis, gks_state_list_t *gkss, double heightFactor,
                   double *scaleFactors, void (*gdp)(int, double *, double *, int, int, int *),
                   void (*wc3towc)(double *, double *, double *))
{
  double bBoxX[16], bBoxY[16];
  double phi;
  int alh, alv;
  double chux, chuy;
  FT_Face face = (FT_Face)gks_ft_get_face(gkss->txfont);

  alh = gkss->txal[0];
  alv = gkss->txal[1];
  chux = gkss->chup[0];
  chuy = gkss->chup[1];

  process_glyphs3d(face, x, y, z, text, axis, 0, gkss, heightFactor, scaleFactors, gdp, wc3towc, bBoxX, bBoxY);
  switch (alh)
    {
    case GKS_K_TEXT_HALIGN_LEFT:
      horiAdvance = 0;
      break;
    case GKS_K_TEXT_HALIGN_CENTER:
      horiAdvance = -0.5 * (bBoxX[1] - bBoxX[0]);
      break;
    case GKS_K_TEXT_HALIGN_RIGHT:
      horiAdvance = -(bBoxX[1] - bBoxX[0]);
      break;
    default:
      horiAdvance = 0;
      break;
    }
  switch (alv)
    {
    case GKS_K_TEXT_VALIGN_TOP:
      vertAdvance = bBoxY[4] - bBoxY[2];
      break;
    case GKS_K_TEXT_VALIGN_CAP:
      vertAdvance = bBoxY[4] - bBoxY[6];
      break;
    case GKS_K_TEXT_VALIGN_HALF:
      vertAdvance = (bBoxY[4] - bBoxY[6]) * 0.5;
      break;
    case GKS_K_TEXT_VALIGN_BASE:
      vertAdvance = 0;
      break;
    case GKS_K_TEXT_VALIGN_BOTTOM:
      vertAdvance = bBoxY[4] - bBoxY[0];
      break;
    default:
      vertAdvance = 0;
    }

  phi = -atan2(chux, chuy); /* character up vector */
  process_glyphs3d(face, x, y, z, text, axis, phi, gkss, heightFactor, scaleFactors, gdp, wc3towc, NULL, NULL);
}

void gks_ft_inq_text3d_extent(double x, double y, double z, char *text, int axis, gks_state_list_t *gkss,
                              double heightFactor, double *scaleFactors,
                              void (*gdp)(int, double *, double *, int, int, int *),
                              void (*wc3towc)(double *, double *, double *), double *pbBoxX, double *pbBoxY)
{
  double bBoxX[16], bBoxY[16];
  double phi;
  double chux, chuy;
  int alh, alv;
  FT_Face face = (FT_Face)gks_ft_get_face(gkss->txfont);

  alh = gkss->txal[0];
  alv = gkss->txal[1];
  chux = gkss->chup[0];
  chuy = gkss->chup[1];

  process_glyphs3d(face, x, y, z, text, axis, 0, gkss, heightFactor, scaleFactors, gdp, wc3towc, bBoxX, bBoxY);
  switch (alh)
    {
    case GKS_K_TEXT_HALIGN_LEFT:
      horiAdvance = 0;
      break;
    case GKS_K_TEXT_HALIGN_CENTER:
      horiAdvance = -0.5 * (bBoxX[1] - bBoxX[0]);
      break;
    case GKS_K_TEXT_HALIGN_RIGHT:
      horiAdvance = -(bBoxX[1] - bBoxX[0]);
      break;
    default:
      horiAdvance = 0;
      break;
    }
  switch (alv)
    {
    case GKS_K_TEXT_VALIGN_TOP:
      vertAdvance = bBoxY[4] - bBoxY[2];
      break;
    case GKS_K_TEXT_VALIGN_CAP:
      vertAdvance = bBoxY[4] - bBoxY[6];
      break;
    case GKS_K_TEXT_VALIGN_HALF:
      vertAdvance = (bBoxY[4] - bBoxY[6]) * 0.5;
      break;
    case GKS_K_TEXT_VALIGN_BASE:
      vertAdvance = 0;
      break;
    case GKS_K_TEXT_VALIGN_BOTTOM:
      vertAdvance = bBoxY[4] - bBoxY[0];
      break;
    default:
      vertAdvance = 0;
    }

  phi = -atan2(chux, chuy); /* character up vector */
  process_glyphs3d(face, x, y, z, text, axis, phi, gkss, heightFactor, scaleFactors, gdp, wc3towc, pbBoxX, pbBoxY);
}

#else

static int init = 0;

int gks_ft_init(void)
{
  gks_perror("FreeType support not compiled in");
  init = 1;
  return 1;
}

int *gks_ft_render(int *x, int *y, int *width, int *height, gks_state_list_t *gkss, const char *text, int length)
{
  if (!init) gks_ft_init();
  return NULL;
}

unsigned char *gks_ft_get_bitmap(int *x, int *y, int *width, int *height, gks_state_list_t *gkss, const char *text,
                                 int length)
{
  if (!init) gks_ft_init();
  return NULL;
}

void *gks_ft_get_face(int textfont)
{
  if (!init) gks_ft_init();
  return NULL;
}

int gks_ft_get_metrics(int font, double fontsize, unsigned int codepoint, unsigned int dpi, double *width,
                       double *height, double *depth, double *advance, double *bearing, double *xmin, double *xmax,
                       double *ymin, double *ymax)
{
  if (!init) gks_ft_init();
  return 0;
}

double gks_ft_get_kerning(int font, double fontsize, unsigned int dpi, unsigned int first_codepoint,
                          unsigned int second_codepoint)
{
  if (!init) gks_ft_init();
  return 0.0;
}

void gks_ft_terminate(void) {}

void gks_ft_text(double x, double y, char *text, gks_state_list_t *gkss,
                 void (*gdp)(int, double *, double *, int, int, int *))
{
  if (!init) gks_ft_init();
}

void gks_ft_inq_text_extent(double x, double y, char *text, gks_state_list_t *gkss,
                            void (*gdp)(int, double *, double *, int, int, int *), double *bBoxX, double *bBoxY)
{
  if (!init) gks_ft_init();
}

void gks_ft_text3d(double x, double y, double z, char *text, int axis, gks_state_list_t *gkss, double heightFactor,
                   double *scaleFactors, void (*gdp)(int, double *, double *, int, int, int *),
                   void (*wc3towc)(double *, double *, double *))
{
  if (!init) gks_ft_init();
}

void gks_ft_inq_text3d_extent(double x, double y, double z, char *text, int axis, gks_state_list_t *gkss,
                              double heightFactor, double *scaleFactors,
                              void (*gdp)(int, double *, double *, int, int, int *),
                              void (*wc3towc)(double *, double *, double *), double *bBoxX, double *bBoxY)
{
  if (!init) gks_ft_init();
}

void gks_ft_set_bearing_x_direction(int direction)
{
  if (!init) gks_ft_init();
}

void gks_ft_inq_bearing_x_direction(int *direction)
{
  if (!init) gks_ft_init();
}

int gks_ft_load_user_font(char *font, int ignore_file_not_found)
{
  if (!init) gks_ft_init();
  return -1;
}

#endif
