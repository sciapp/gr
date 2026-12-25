
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(VMS) && !defined(_WIN32)
#include <unistd.h>
#endif

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#endif

#if defined(cray) || defined(__SVR4) || defined(_WIN32) || defined(__EMSCRIPTEN__)
#include <fcntl.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#endif

#include <sys/stat.h>
#include <sys/types.h>

#include "gkscore.h"

/*
 * Memory output
 *
 * A workstation opened with the path "!mem" or "!mem.<type>" writes its output to a buffer owned by the GKS core. The
 * core replaces this path by an internal one which contains the address of the buffer. Opening the internal path for
 * writing yields a virtual file descriptor, so that drivers can use the functions below for files and memory alike. As
 * with files, opening the path discards the previous content, i.e. the buffer contains the most recent page.
 *
 * Plugins are linked against their own static copy of GKS and thus need the address to access the buffer of the core.
 * It is only allocated by the core, which is why data is written using a function pointer.
 */

#define MEMORY_PATH "!sink@"
#define MEMORY_FD 0x40000000 /* virtual file descriptor */
#define MEMORY_INCREMENT 32768

static void write_memory(gks_memory_t *memory, const void *buf, size_t count)
{
  if (count > memory->capacity - memory->size)
    {
      size_t capacity = memory->capacity + memory->capacity / 2 + MEMORY_INCREMENT;
      unsigned char *data;

      if (capacity < memory->size + count) capacity = memory->size + count;
      data = (unsigned char *)realloc(memory->data, capacity);
      if (data == NULL) gks_fatal_error("can't re-allocate memory");

      memory->data = data;
      memory->capacity = capacity;
    }
  memcpy(memory->data + memory->size, buf, count);
  memory->size += count;
}

int gks_is_memory_path(const char *path)
{
  return path != NULL && strncmp(path, "!mem", 4) == 0 && (path[4] == '\0' || path[4] == '.');
}

static gks_memory_t core_memory = {NULL, 0, 0, write_memory};

static gks_memory_t *memory_file = NULL; /* buffer that is currently open for writing */

/* Discard the content of the buffer and return the internal path */
char *gks_open_memory(void)
{
  char path[64];

  core_memory.size = 0;
  snprintf(path, sizeof(path), MEMORY_PATH "%p", (void *)&core_memory);

  return gks_strdup(path);
}

gks_memory_t *gks_get_memory(void)
{
  return &core_memory;
}

void gks_free_memory(void)
{
  free(core_memory.data);
  core_memory.data = NULL;
  core_memory.size = core_memory.capacity = 0;
}

static int open_memory(const char *path)
{
  void *memory = NULL;

  /* any page number or file type added by `gks_filepath` is ignored */
  if (sscanf(path, MEMORY_PATH "%p", &memory) != 1 || memory == NULL)
    {
      gks_perror("invalid memory path (%s)", path);
      return -1;
    }

  memory_file = (gks_memory_t *)memory;
  memory_file->size = 0;

  return MEMORY_FD;
}

int gks_open_file(const char *path, const char *mode)
{
  int fd, flags, omode;
#ifdef _WIN32
  wchar_t w_path[MAX_PATH];
#endif

  if (*mode == 'w' && strncmp(path, MEMORY_PATH, strlen(MEMORY_PATH)) == 0) return open_memory(path);

  switch (*mode)
    {
    case 'r':
#if defined(_WIN32)
      flags = O_RDONLY | O_BINARY;
#else
      flags = O_RDONLY;
#endif
      omode = 0;
      break;

    case 'w':
#if defined(_WIN32)
      flags = O_CREAT | O_TRUNC | O_WRONLY | O_BINARY;
      omode = S_IREAD | S_IWRITE;
#else
      flags = O_CREAT | O_TRUNC | O_WRONLY;
      omode = 0644;
#endif
      break;

    default:
      return -1;
    }

#ifdef _WIN32
  MultiByteToWideChar(CP_UTF8, 0, path, strlen(path) + 1, w_path, MAX_PATH);
  fd = _wopen(w_path, flags, omode);
#else
  fd = open(path, flags, omode);
#endif
  if (fd < 0)
    {
      gks_perror("file open error (%s)", path);
      perror("open");
    }

  return fd;
}

int gks_read_file(int fd, void *buf, int count)
{
  int cc;

#ifdef _WIN32
  cc = _read(fd, buf, count);
#else
  cc = read(fd, buf, count);
#endif
  if (cc != count)
    {
      gks_perror("file read error (fd=%d, cc=%d)", fd, cc);
      if (cc == -1) perror("read");
    }

  return cc;
}

int gks_write_file(int fd, void *buf, int count)
{
  int cc;

  if (fd == MEMORY_FD && memory_file != NULL)
    {
      if (count > 0) memory_file->write(memory_file, buf, count);
      return count;
    }

#ifdef _WIN32
  cc = _write(fd, buf, count);
#else
  cc = write(fd, buf, count);
#endif
  if (cc != count)
    {
      gks_perror("file write error (fd=%d, cc=%d)", fd, cc);
      if (cc == -1) perror("write");
    }

  return cc;
}

int gks_close_file(int fd)
{
  int result;

  if (fd == MEMORY_FD && memory_file != NULL)
    {
      memory_file = NULL;
      return 0;
    }

#ifdef _WIN32
  result = _close(fd);
#else
  result = close(fd);
#endif
  if (result < 0)
    {
      gks_perror("file close error (fd=%d)", fd);
      perror("close");
    }

  return result;
}
