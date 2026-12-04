#ifndef MINIWEB_PORTABLE_H
#define MINIWEB_PORTABLE_H

/*
 * portable.h - thin compatibility layer.
 * Primary target is Linux/macOS (POSIX).  The few #ifdef branches here also
 * allow the very same source tree to be compiled on Windows with MinGW-w64
 * (POSIX-threads build), which is handy when developing on Windows.
 */

/* Ask libc for the POSIX declarations we use (clock_gettime, realpath, ...)
 * even when compiled in strict -std=c11 mode. */
#ifndef _WIN32
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#  ifndef _DEFAULT_SOURCE
#    define _DEFAULT_SOURCE 1
#  endif
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include <time.h>
#include <ctype.h>
#include <pthread.h>

#ifdef _WIN32
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <windows.h>
#  include <io.h>
#  include <direct.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  ifndef PATH_MAX
#    define PATH_MAX 260
#  endif
#  define mw_close(fd)        closesocket((fd))
#  define mw_invalid_socket   INVALID_SOCKET
#  define mw_shutdown_write   SD_SEND
#  define strcasecmp          _stricmp
#  define strncasecmp         _strnicmp
static inline void mw_net_init(void)    { WSADATA w; (void)WSAStartup(MAKEWORD(2, 2), &w); }
static inline void mw_net_cleanup(void) { (void)WSACleanup(); }
#else
#  include <unistd.h>
#  include <sys/socket.h>
#  include <sys/select.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <sys/time.h>
#  include <netinet/in.h>
#  include <arpa/inet.h>
#  include <netdb.h>
#  include <fcntl.h>
#  include <dirent.h>
#  include <strings.h>        /* strcasecmp */
#  define mw_close(fd)        close((fd))
#  define mw_invalid_socket   (-1)
#  define mw_shutdown_write   SHUT_WR
#  define mw_net_init(void)   ((void)0)
#  define mw_net_cleanup(void) ((void)0)
#endif

/* SIGPIPE is ignored in server.c, so MSG_NOSIGNAL is only a belt-and-braces
 * measure on platforms that provide it. */
#ifndef MSG_NOSIGNAL
#  define MSG_NOSIGNAL 0
#endif

/* Cross-platform monotonic-ish timestamp in milliseconds. */
static inline long mw_now_ms(void)
{
#ifdef _WIN32
    return (long)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
#endif
}

#endif /* MINIWEB_PORTABLE_H */
