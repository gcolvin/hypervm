#ifndef VMUTILS_H
#define VMUTILS_H

// commonly needed include files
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
#include <string.h>
#include <strings.h>

// very simple tracing and error reporting
//
#ifdef NDEBUG
   #define OK(msg)   {}
   #define WARN(msg) {}
#else
   #define OK(msg)   fprintf(stderr, "%d: OK   %s\n", getpid(), msg)
   #define WARN(msg) (fprintf(stderr, "WARN %s %d=%s %s %d\n", \
                              msg, errno, strerror(errno), __FILE__, __LINE__), \
                      exit(EXIT_FAILURE))
#endif

#define ERR(msg)  (fprintf(stderr, "ERR  %s %d=%s %s %d\n", \
                           msg, errno, strerror(errno), __FILE__, __LINE__), \
                   exit(EXIT_FAILURE))

#define HTTP(msg) \
                  (fprintf(stdout, "ERR  $d=%s %d=%s %s %d\n", \
                           msg, errno, strerror(errno), __FILE__, __LINE__)) \

// safe I/O
int copy_file(int infd, int outfd, long max);
int read_line(int fd, int siz, char buf[siz]);

#endif // VMUTILS_H
