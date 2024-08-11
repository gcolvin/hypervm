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

// very simple tracing and error reporting
//
#ifdef NDEBUG
   #define OK(msg)   {}
   #define WARN(msg) {}
   #define ERR(msg)  (fprintf(stderr, "ERR  %s: %s: %s %d\n", \
                              msg, strerror(errno), __FILE__, __LINE__), \
                      exit(EXIT_FAILURE))
#else
   #define OK(msg)   fprintf(stderr, "%d: OK   %s\n", getpid(), msg)
   #define WARN(msg) fprintf(stderr, "%d: WARN %s: %s %d\n", \
                             getpid(),  msg, __FILE__, __LINE__)
   #define ERR(msg)  (fprintf(stderr, "%d: ERR   %s: %s %d: %s\n", \
                               getpid(), msg, __FILE__, __LINE__, strerror(errno)), \
                      exit(EXIT_FAILURE))
#endif

// safe I/O
int copy_file(int infd, int outfd, long max);
int read_line(int fd, int siz, char buf[siz]);

#endif // VMUTILS_H
