#ifndef __FreeBSD__
#ifdef __unix__
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#ifndef _WIN32
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <sys/time.h>
#include <pthread.h>
#include <unistd.h>
#include <signal.h>
#include <sys/errno.h>
#else
#define __STRSAFE__NO_INLINE
#define STRSAFE_NO_DEPRECATE
#define _WIN32_WINNT 0x0602
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <strsafe.h>
#endif

#include "gks.h"
#include "gkscore.h"


#define SOCKET_FUNCTION_UNKNOWN 0
#define SOCKET_FUNCTION_CREATE_WINDOW 1
#define SOCKET_FUNCTION_DRAW 2
#define SOCKET_FUNCTION_IS_ALIVE 3
#define SOCKET_FUNCTION_CLOSE_WINDOW 4
#define SOCKET_FUNCTION_IS_RUNNING 5
#define SOCKET_FUNCTION_INQ_WS_STATE 6
#define SOCKET_FUNCTION_SAMPLE_LOCATOR 7
#define SOCKET_FUNCTION_SET_WINDOW_ID 8


#ifndef MAXPATHLEN
#define MAXPATHLEN 1024
#endif

#define DEFAULT_PORT "8410"

/*
 * Each window has its own connection to gksqt, which creates one widget per connection. Therefore, all requests and
 * replies refer to a window implicitly.
 */
typedef struct window_t
{
  int id;
  int s;
  gks_display_list_t dl;
  double aspect_ratio;
  struct window_t *next;
} window_t;

typedef struct
{
  int wstype;
  int open_ws_args[3];
  window_t *windows;
  window_t *win; /* currently selected window */
} ws_state_list;

static gks_state_list_t *gkss;

static int is_running = 0;

#ifdef _WIN32

static int wsa_initialized = 0;

#define CMD_LINE_LEN (32767 + 14)
/*
 * The maximum length of an environment variable is 32767 characters plus 10 characters for 'cmd.exe /c ""'
 */

#define BUFFER_LEN 255

static DWORD WINAPI gksqt_thread(LPVOID parm)
{
  wchar_t *cmd = (char *)parm;
  wchar_t w_cmd_line[CMD_LINE_LEN];
  wchar_t buffer[BUFFER_LEN];
  wchar_t *currentDirectory = NULL;
  STARTUPINFOW startupInfo;
  PROCESS_INFORMATION processInformation;

  StringCbPrintfW(w_cmd_line, sizeof(w_cmd_line), L"cmd.exe /c \"%ls\"", cmd);

  if (!GetEnvironmentVariableW(L"WSLENV", buffer, BUFFER_LEN))
    {
      GetWindowsDirectoryW(buffer, BUFFER_LEN);
      currentDirectory = buffer;
    }
  ZeroMemory(&startupInfo, sizeof(startupInfo));
  startupInfo.cb = sizeof(startupInfo);
  ZeroMemory(&processInformation, sizeof(processInformation));

  is_running = 1;
  if (!CreateProcessW(NULL, w_cmd_line, NULL, NULL, FALSE,
                      CREATE_DEFAULT_ERROR_MODE | CREATE_NO_WINDOW | DETACHED_PROCESS, NULL, currentDirectory,
                      &startupInfo, &processInformation))
    {
      fprintf(stderr, "CreateProcessW failed (%d).\n", GetLastError());
    }
  else
    {
      WaitForSingleObject(processInformation.hThread, INFINITE);
    }
  is_running = 0;

  CloseHandle(processInformation.hProcess);
  CloseHandle(processInformation.hThread);

  return 0;
}

#else

static void *gksqt_thread(void *arg)
{
  int retstat = 0;
#ifdef __APPLE__
  sigset_t blockMask, origMask;
  struct sigaction saIgnore, saOrigQuit, saOrigInt, saDefault;
  pid_t pid;

  sigemptyset(&blockMask);
  sigaddset(&blockMask, SIGCHLD);
  sigprocmask(SIG_BLOCK, &blockMask, &origMask);

  saIgnore.sa_handler = SIG_IGN;
  saIgnore.sa_flags = 0;
  sigemptyset(&saIgnore.sa_mask);
  sigaction(SIGINT, &saIgnore, &saOrigInt);
  sigaction(SIGQUIT, &saIgnore, &saOrigQuit);

  is_running = 1;
  if ((pid = fork()) == 0)
    {
      saDefault.sa_handler = SIG_DFL;
      saDefault.sa_flags = 0;
      sigemptyset(&saDefault.sa_mask);

      if (saOrigInt.sa_handler != SIG_IGN) sigaction(SIGINT, &saDefault, NULL);
      if (saOrigQuit.sa_handler != SIG_IGN) sigaction(SIGQUIT, &saDefault, NULL);

      sigprocmask(SIG_SETMASK, &origMask, NULL);
      execl("/bin/sh", "sh", "-c", (char *)arg, (char *)NULL);

      _exit(127);
    }
  if (pid == -1)
    {
      fprintf(stderr, "Fork failed\n");
      retstat = -1;
    }
  else
    {
      int status;
      while (waitpid(pid, &status, 0) == -1)
        {
          if (errno != EINTR)
            {
              retstat = WIFEXITED(status) != 0 ? WEXITSTATUS(status) : -1;
              break;
            }
        }
    }
  is_running = 0;

  sigprocmask(SIG_SETMASK, &origMask, NULL);
  sigaction(SIGINT, &saOrigInt, NULL);
  sigaction(SIGQUIT, &saOrigQuit, NULL);
#else
  is_running = 1;
  retstat = system((char *)arg);
  is_running = 0;
#endif

  return retstat == 0 ? arg : NULL;
}

#endif

static int start(void *cmd)
{
#ifdef _WIN32
  DWORD thread;

  if (CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)gksqt_thread, cmd, 0, &thread) == NULL) return -1;
#else
  pthread_t thread;

  if (pthread_create(&thread, NULL, gksqt_thread, cmd)) return -1;
#endif
  return 0;
}

static int connect_socket(char *server, char *servname, int quiet)
{
  int rc, s;
  struct addrinfo hints, *res = NULL;
  int opt;

#if defined(_WIN32)
  if (!wsa_initialized)
    {
      WORD wVersionRequested = MAKEWORD(1, 1);
      WSADATA wsaData;

      if (WSAStartup(wVersionRequested, &wsaData) != 0)
        {
          fprintf(stderr, "Can't find a usable WinSock DLL\n");
          return -1;
        }
      wsa_initialized = 1;
    }
#endif

  memset(&hints, 0x00, sizeof(hints));
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;

  if ((rc = getaddrinfo(server, servname, &hints, &res)) != 0)
    {
      hints.ai_family = AF_INET6;
      if ((rc = getaddrinfo(server, servname, &hints, &res)) != 0)
        {
          if (!quiet)
            {
              fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(rc));
            }
          return -1;
        }
    }

  s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
  if (s < 0)
    {
      if (!quiet) perror("socket");
      freeaddrinfo(res);
      return -1;
    }

  opt = 1;
#ifdef SO_REUSEADDR
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (char *)&opt, sizeof(opt));
#endif

  if (connect(s, res->ai_addr, res->ai_addrlen) < 0)
    {
      if (!quiet) perror("connect");
      freeaddrinfo(res);
      return -1;
    }

  freeaddrinfo(res);

  return s;
}

static int open_socket(int wstype)
{
  char *env, *display = NULL, *server = NULL, *servname = NULL;
#ifdef _WIN32
  wchar_t command[CMD_LINE_LEN], w_env[MAXPATHLEN];
#else
  const char *command = NULL;
  char *cmd = NULL;
#endif
  size_t retry_count, max_retry_count = 20;
  int s;

  /* In order to not sleep an excessive amount start with a short sleep time and then ramp
     it up to `max_sleep_time` */
  int sleep_ms;
  int ms_to_ns = 1000000;
  int initial_sleep_time_ms[] = {5, 10, 25, 50, 100};
  int max_sleep_time_ms = 300;
  size_t n_initial_times = sizeof(initial_sleep_time_ms) / sizeof(initial_sleep_time_ms[0]);
  max_retry_count += n_initial_times;

  env = (char *)getenv("GKS_DISPLAY");
  if (!env) env = (char *)getenv("GKS_CONID");
  if (!env) env = (char *)getenv("GKSconid");

  if (env != NULL)
    {
      display = (char *)strdup(env);

      if (strchr(display, ':') != display)
        {
          server = strtok(display, ":");
          servname = strtok(NULL, ":");
        }
      else
        servname = strtok(display, ":");
    }

  if (server == NULL) server = "127.0.0.1";

  if (servname == NULL) servname = DEFAULT_PORT;

  if (wstype >= 411 && wstype <= 413)
    {
#ifdef _WIN32
      if (!GetEnvironmentVariableW(L"GKS_QT", command, CMD_LINE_LEN))
        {
          if (!GetEnvironmentVariableW(L"GRDIR", w_env, MAXPATHLEN))
            {
              StringCbPrintfW(command, sizeof(command), L"%S\\bin\\gksqt.exe", GRDIR);
            }
          else
            {
              StringCbPrintfW(command, sizeof(command), L"%ws\\bin\\gksqt.exe", w_env);
            }
        }
#else
      command = gks_getenv("GKS_QT");
      if (command == NULL)
        {
          env = gks_getenv("GRDIR");
          if (env == NULL) env = GRDIR;

          cmd = (char *)gks_malloc(MAXPATHLEN);
#ifdef __APPLE__
          snprintf(cmd, MAXPATHLEN, "%s/Applications/gksqt.app/Contents/MacOS/gksqt", env);
#else
          snprintf(cmd, MAXPATHLEN, "%s/bin/gksqt", env);
#endif
          command = cmd;
        }
#endif
    }

  if (!gks_getenv("QT_AUTO_SCREEN_SCALE_FACTOR"))
    {
#ifdef _WIN32
      putenv("QT_AUTO_SCREEN_SCALE_FACTOR=1");
#else
      setenv("QT_AUTO_SCREEN_SCALE_FACTOR", "1", 1);
#endif
    }

  for (retry_count = 1; retry_count <= max_retry_count; retry_count++)
    {
      if ((s = connect_socket(server, servname, retry_count != max_retry_count)) == -1)
        {
          if (command != NULL && retry_count == 1)
            {
              /* For Julia BinaryBuilder environments the command string can be set to ""
                 because in this case gksqt is started by the GR.jl wrapper script */
              if (*command)
                {
                  if (start((void *)command) != 0) gks_perror("could not auto-start GKS Qt application");
                }
            }
          sleep_ms = retry_count <= n_initial_times ? initial_sleep_time_ms[retry_count - 1] : max_sleep_time_ms;
#ifndef _WIN32
          {
            struct timespec delay;
            delay.tv_sec = 0;
            delay.tv_nsec = sleep_ms * ms_to_ns;
            while (nanosleep(&delay, &delay) == -1);
          }
#else
          Sleep(sleep_ms);
#endif
        }
      else
        break;
    }

  is_running = (retry_count <= max_retry_count);

  if (display != NULL) free(display);
#ifndef _WIN32
  if (cmd != NULL) free(cmd);
#endif

  return s;
}

#ifdef _WIN32
static void win_perror(char *text)
{
  wchar_t *s = NULL;
  FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                 WSAGetLastError(), MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPWSTR)&s, 0, NULL);
  fprintf(stderr, "%s: %S\n", text, s);
  LocalFree(s);
}
#endif

static int send_socket(int s, char *buf, int size, int ignore_error)
{
  int sent, n = 0;

  /*
   * If this routine is called from an exit handler, the WinSock library might already be unloaded, leading to sending
   * errors. This cannot be avoided, so always ignore send errors if called from an exit handler.
   */
  if (gkss != NULL && gkss->in_exit_handler) ignore_error = 1;

  for (sent = 0; sent < size; sent += n)
    {
      if ((n = send(s, buf + sent, size - sent, 0)) == -1)
        {
          if (!ignore_error)
            {
#ifdef _WIN32
              win_perror("send");
#else
              perror("send");
#endif
            }
          is_running = 0;
          return -1;
        }
    }
  return sent;
}

static int read_socket(int s, char *buf, int size, int ignore_error)
{
  int read, n = 0;
  for (read = 0; read < size; read += n)
    {
      if ((n = recv(s, buf + read, size - read, 0)) <= 0)
        {
          if (n != 0 && !ignore_error)
            {
#ifdef _WIN32
              win_perror("read");
#else
              perror("read");
#endif
            }
          is_running = 0;
          return -1;
        }
    }
  return read;
}

static int close_socket(int s)
{
#if defined(_WIN32)
  closesocket(s);
#else
  close(s);
#endif
#if defined(_WIN32) && !defined(__GNUC__)
  WSACleanup();
  wsa_initialized = 0;
#endif
  return 0;
}

static int is_gksqt(const ws_state_list *wss)
{
  return wss->wstype >= 411 && wss->wstype <= 413;
}

static window_t *add_window(ws_state_list *wss, int id)
{
  window_t *win = (window_t *)gks_malloc(sizeof(window_t)), **last;

  win->id = id;
  win->s = -1;
  memset(&win->dl, 0, sizeof(win->dl));
  win->aspect_ratio = 1.0;
  win->next = NULL;

  for (last = &wss->windows; *last != NULL; last = &(*last)->next);
  *last = win;

  return win;
}

static void send_window_id(ws_state_list *wss, window_t *win)
{
  /* The id is only needed to distinguish multiple windows. Do not send it otherwise to stay compatible with gksqt
   * versions which don't know this request. */
  if (win->s != -1 && is_gksqt(wss) && wss->windows->next != NULL)
    {
      char request[1 + sizeof(int)];
      request[0] = SOCKET_FUNCTION_SET_WINDOW_ID;
      memcpy(request + 1, &win->id, sizeof(int));
      send_socket(win->s, request, sizeof(request), 0);
    }
}

/* Ensure that the current window is connected, returns 0 if no connection could be established */
static int check_socket_connection(ws_state_list *wss)
{
  window_t *win = wss->win;
  int is_connected;

  if (is_gksqt(wss))
    {
      /* `is_running` is shared by all windows, thus it can't be used to detect that a single window was closed */
      char request_type = SOCKET_FUNCTION_IS_ALIVE;
      char reply;
      is_connected =
          win->s != -1 && send_socket(win->s, &request_type, sizeof(request_type), 1) == sizeof(request_type) &&
          read_socket(win->s, &reply, sizeof(reply), 1) == sizeof(reply) && reply == SOCKET_FUNCTION_IS_ALIVE;
    }
  else
    is_connected = win->s != -1 && is_running;

  if (!is_connected)
    {
      if (win->s != -1) close_socket(win->s);
      win->s = open_socket(wss->wstype);
      if (win->s != -1 && is_gksqt(wss))
        {
          /* workstation information was already read during OPEN_WS */
          int nbytes;
          if (read_socket(win->s, (char *)&nbytes, sizeof(int), 0) == sizeof(int))
            {
              char *buf = gks_malloc(nbytes - (int)sizeof(int));
              read_socket(win->s, buf, nbytes - (int)sizeof(int), 0);
              gks_free(buf);
            }
          send_window_id(wss, win);
        }
    }

  return win->s != -1;
}

static void select_window(ws_state_list *wss, int id)
{
  window_t *previous = wss->win, *win;

  for (win = wss->windows; win != NULL && win->id != id; win = win->next);

  if (win == NULL)
    {
      int is_second_window = wss->windows->next == NULL;

      /* the connection is established as soon as it is needed */
      win = add_window(wss, id);
      /* `gkss` already contains the state of the new window */
      gks_dl_write_item(&win->dl, OPEN_WS, 3, 1, 3, wss->open_ws_args, 0, NULL, 0, NULL, 0, NULL, gkss);

      /* the first window was opened without an id */
      if (is_second_window) send_window_id(wss, wss->windows);
    }
  win->dl.state = previous->dl.state;
  wss->win = win;
}

static void close_window(ws_state_list *wss, window_t *win)
{
  if (win->s != -1)
    {
      if (is_gksqt(wss))
        {
          char request_type = SOCKET_FUNCTION_CLOSE_WINDOW;
          char reply;
          send_socket(win->s, &request_type, 1, 0);
          /*
           * Wait for a close reply to give gksqt time to close its server socket. When the reply is received, the gksqt
           * server socket is guaranteed to be closed if this was the last active connection.
           * This avoids opening new connections to a closing gksqt application resulting in broken sockets / pipes.
           */
          read_socket(win->s, &reply, sizeof(reply), 1);
        }
      close_socket(win->s);
    }
  if (win->dl.buffer) free(win->dl.buffer);
  gks_free(win);
}

void gks_drv_socket(int fctid, int dx, int dy, int dimx, int *ia, int lr1, double *r1, int lr2, double *r2, int lc,
                    char *chars, void **ptr)
{
  ws_state_list *wss;
  char request_type;

  wss = (ws_state_list *)*ptr;

  switch (fctid)
    {
    case 2:
      gkss = (gks_state_list_t *)*ptr;
      wss = (ws_state_list *)gks_malloc(sizeof(ws_state_list));

      wss->wstype = ia[2];
      wss->windows = NULL;
      wss->win = add_window(wss, 1);
      wss->win->s = open_socket(ia[2]);
      if (wss->win->s == -1)
        {
          gks_perror("\
the graphics window could not be opened because no connection to the GKS \
Qt driver could be established. Please check all Qt warnings to determine \
whether (or why) 'gksqt' could not be started.\n");

          gks_free(wss->win);
          gks_free(wss);
          wss = NULL;

          ia[0] = ia[1] = 0;
        }
      else
        {
          *ptr = wss;
          if (is_gksqt(wss))
            {
              /* get workstation information */
              int nbytes;
              struct
              {
                int nbytes;
                double mwidth;
                double mheight;
                int width;
                int height;
                char name[6];
              } workstation_information = {sizeof(workstation_information), 0, 0, 0, 0, ""};
              if (read_socket(wss->win->s, (char *)&nbytes, sizeof(int), 0) == sizeof(int) &&
                  nbytes == workstation_information.nbytes)
                {
                  read_socket(wss->win->s, (char *)&workstation_information + sizeof(int), nbytes - (int)sizeof(int),
                              0);
                  ia[0] = workstation_information.width;
                  ia[1] = workstation_information.height;
                  r1[0] = workstation_information.mwidth;
                  r2[0] = workstation_information.mheight;
                }
            }
          memcpy(wss->open_ws_args, ia, sizeof(wss->open_ws_args));
          /*
           * TODO: Send `CREATE_WINDOW` on open workstation or implicit window creation?
           * request_type = SOCKET_FUNCTION_CREATE_WINDOW;
           * send_socket(wss->win->s, &request_type, 1, 0);
           */
        }
      break;

    case 3:
      while (wss->windows != NULL)
        {
          window_t *next = wss->windows->next;
          close_window(wss, wss->windows);
          wss->windows = next;
        }
      gks_free(wss);
      wss = NULL;
      break;

    case 8:
      if (ia[1] & GKS_K_PERFORM_FLAG)
        {
          if (!check_socket_connection(wss)) break;
          request_type = SOCKET_FUNCTION_DRAW;
          if (is_gksqt(wss))
            {
              send_socket(wss->win->s, &request_type, 1, 0);
            }
          send_socket(wss->win->s, (char *)&wss->win->dl.nbytes, sizeof(int), 0);
          send_socket(wss->win->s, wss->win->dl.buffer, wss->win->dl.nbytes, 0);
        }
      break;

    case 54: /* set workstation window */
      wss->win->aspect_ratio = (r1[1] - r1[0]) / (r2[1] - r2[0]);
      break;

    case 209: /* inq_ws_state */
      if (!check_socket_connection(wss))
        {
          /* unknown size, GKS falls back to the workstation viewport */
          ia[0] = ia[1] = 0;
          r1[0] = 1.0;
          break;
        }
      if (is_gksqt(wss))
        {
          char reply[1 + sizeof(gks_ws_state_t)];
          request_type = SOCKET_FUNCTION_INQ_WS_STATE;
          if (send_socket(wss->win->s, &request_type, 1, 0) <= 0)
            {
              break;
            }
          if (read_socket(wss->win->s, reply, sizeof(reply), 0) <= 0)
            {
              break;
            }
          if (reply[0] == SOCKET_FUNCTION_INQ_WS_STATE)
            {
              const gks_ws_state_t *state = (const gks_ws_state_t *)&reply[1];
              if (state->width > state->height * wss->win->aspect_ratio)
                {
                  ia[0] = (int)(state->height * wss->win->aspect_ratio + 0.5);
                  ia[1] = state->height;
                }
              else
                {
                  ia[0] = state->width;
                  ia[1] = (int)(state->width / wss->win->aspect_ratio + 0.5);
                }
              r1[0] = state->device_pixel_ratio;
            }
          else
            {
              ia[0] = 500;
              ia[1] = 500;
              r1[0] = 1.0;
            }
        }
      break;

    case 210: /* sample locator */
      if (!check_socket_connection(wss))
        {
          r1[0] = r2[0] = 0;
          ia[0] = -1;
          return;
        }
      if (is_gksqt(wss))
        {
          char reply[1 + sizeof(gks_locator_t)];
          request_type = SOCKET_FUNCTION_SAMPLE_LOCATOR;
          if (send_socket(wss->win->s, &request_type, 1, 0) <= 0)
            {
              ia[0] = -1;
              break;
            }
          if (read_socket(wss->win->s, reply, sizeof(reply), 0) <= 0)
            {
              ia[0] = -1;
              break;
            }
          if (reply[0] == SOCKET_FUNCTION_SAMPLE_LOCATOR)
            {
              const gks_locator_t *locator = (const gks_locator_t *)&reply[1];
              r1[0] = locator->x;
              r2[0] = locator->y;
              ia[0] = locator->status;
            }
          else
            {
              r1[0] = 0;
              r2[0] = 0;
              ia[0] = -1;
            }
        }
      return;

    case SELECT_WINDOW:
      select_window(wss, ia[0]);
      return;
    }

  if (wss != NULL)
    {
      gks_dl_write_item(&wss->win->dl, fctid, dx, dy, dimx, ia, lr1, r1, lr2, r2, lc, chars, gkss);
    }
}
