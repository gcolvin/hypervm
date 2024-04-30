#ifndef VMUTILS_H
#define VMUTILS_H

// commonly needed include files
//
#include <errno.h>
#include <fcntl.h>
#include <regex.h>
#include <signal.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdio_ext.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>

// very simple tracing and error reporting
//
#ifdef NDEBUG
   #define OK(msg)   {}
   #define WARN(msg) {}
   #define ERR(msg)  (fprintf(stderr, "ERR  %s: %s", msg, strerror(errno)), \
                      exit(EXIT_FAILURE))
#else
   #define OK(msg)   fprintf(stderr, "OK   %s", msg)
   #define WARN(msg) fprintf(stderr, "WARN %s: %s", msg, strerror(errno))
   #define ERR(msg)  (fprintf(stderr, "ERR  %s: %s", msg, strerror(errno)), \
                      exit(EXIT_FAILURE))
#endif

// why doesn't the standard library have something like these?
int copy_file(int infd, int outfd);
int read_line(FILE* fp, int max, char buf[max]);

#endif // VMUTILS_H
