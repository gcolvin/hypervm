#ifndef VMUTILS_H
#define VMUTILS_H

// commonly needed include files
#include <sys/param.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <unistd.h>
#include <signal.h>
#include <regex.h>
#include <fcntl.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>

// very simple tracing and error reporting
//
#ifdef NDEBUG
   #define OK(msg)   {}
   #define WARN(msg) {}
#else
   #define OK(msg)   fprintf(stderr, "%d: OK   \"%s\"\n", getpid(), msg)
   #define WARN(msg) (fprintf(stderr, "%d: WARN \"%s\" %d=\"%s\" %s:%d\n", getpid(), \
                              msg, errno, strerror(errno), __FILE__, __LINE__))
#endif
#define ERR(msg)  (fprintf(stderr, "%d: ERR  \"%s\" %d=\"%s\" %s:%d\n", getpid(), \
                           msg, errno, strerror(errno), __FILE__, __LINE__), \
                   exit(EXIT_FAILURE))
#define ERRX(msg, regex, fieldx, err, errbuf, n) \
                  (regerror(err, fieldx, errbuf, n), \
                   fprintf(stderr, "%d: ERRX \"%s\" /%s/ %d=\"%s\" %s:%d\n", getpid(), \
                           msg, regex, err, errbuf, __FILE__, __LINE__), \
                   exit(EXIT_FAILURE))

#define HTTP(msg) (fprintf(stdout, "HTTP/1.1 %s\n", msg))
#define ERRHTTP(msg) (fprintf(stdout, "HTTP/1.1 %s %s:%d\n", msg, __FILE__, __LINE__))

// safe I/O
int copy_file(int infd, int outfd, long max);
int read_line(int fd, int siz, char buf[siz]);

#ifdef PIPE_BUF
   #define BUF_SIZ PIPE_BUF
#else
   #define BUF_SIZ 512
#endif

int tmp_file(const char* path, char tmp_name[FILENAME_MAX]);

#endif // VMUTILS_H
