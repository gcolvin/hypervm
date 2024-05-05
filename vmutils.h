#ifndef VMUTILS_H
#define VMUTILS_H

// trial and error to find this value to make fdopen() work
#define _POSIX_C_SOURCE 200809L

// commonly needed include files
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <regex.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <arpa/inet.h>
#include <netinet/in.h>

// very simple tracing and error reporting
//
#ifdef NDEBUG
   #define OK(msg)   {}
   #define WARN(msg) {}
   #define ERR(msg)  (fprintf(stderr, "ERR  %s: %s\n", msg, strerror(errno)), \
                      exit(EXIT_FAILURE))
#else
   #define OK(msg)   fprintf(stderr, "OK   %s\n", msg)
   #define WARN(msg) fprintf(stderr, "WARN %s: %s\n", msg, strerror(errno))
   #define ERR(msg)  (fprintf(stderr, "ERR  %s: %s\n", msg, strerror(errno)), \
                      exit(EXIT_FAILURE))
#endif

// why doesn't the standard library have something like these?
int copy_file(int infd, int outfd);
int read_line(FILE* fp, int max, char buf[max]);

#endif // VMUTILS_H
