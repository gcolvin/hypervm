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
#include <time.h>
#include <fcntl.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <limits.h>


// very simple tracing and error reporting
//
#ifdef NDEBUG
   #define OK(msg)   {}
   #define WARN(msg) {}
#else
   #define OK(msg)   (fprintf(stderr, "%d:%s:%d\t OK   \"%s\"\n", \
                              getpid(), __FILE__, __LINE__, msg), fflush(stderr))
   #define WARN(msg) (fprintf(stderr, "%d:%s:%d\t WARN \"%s\" %d=\"%s\"\n", \
                              getpid(), __FILE__, __LINE__, msg, \
                              errno, strerror(errno)), fflush(stderr))
#endif
#define ERR(msg)     (fprintf(stderr, "%d:%s:%d\t ERR  \"%s\" %d=\"%s\"\n", \
                              getpid(), __FILE__, __LINE__, msg, \
                              errno, strerror(errno)), fflush(stderr), \
                      exit(EXIT_FAILURE))
#define HTTP(msg)    (fprintf(stdout, "HTTP/1.1 %s\n", msg), fflush(stdout))

// safe I/O
int append_file(int infd, int outfd, long max);
int write_all(int fd, const void* buf, size_t n);
int read_char(int fd);
int read_line(int fd, int siz, char buf[siz]);

// bind socket to local address and return descriptor
int bind_local(const char* pathname);

// bind socket to internet address and return descriptor
int bind_inet(const char* address, int port);

#ifdef PIPE_BUF
   #define BUF_SIZ PIPE_BUF
#else
   #define BUF_SIZ 4096
#endif

#endif // VMUTILS_H
