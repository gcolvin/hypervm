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

// very simple tracing and error reporting
//
#ifdef NDEBUG
   #define OK(msg)   {}
   #define WARN(msg) {}
#else
   #define OK(msg)    fprintf(stderr, "%d:%s:%d\t OK  \"%s\"\n", \
                              getpid(), __FILE__, __LINE__, msg)
   #define WARN(msg) (fprintf(stderr, "%d:%s:%d\t WARN \"%s\" %d=\"%s\"\n", \
                              getpid(), __FILE__, __LINE__, msg, \
                              errno, strerror(errno)))
#endif
#define ERR(msg)     (fprintf(stderr, "%d:%s:%d\t ERR  \"%s\" %d=\"%s\"\n", \
                              getpid(), __FILE__, __LINE__, \
                              msg, errno, strerror(errno)), \
                      exit(EXIT_FAILURE))
#define HTTP(msg)    (fprintf(stdout, "HTTP/1.1 %s\n", msg))

// safe I/O
int copy_file(int infd, int outfd, long max);
int read_line(int fd, int siz, char buf[siz]);

#ifdef PIPE_BUF
   #define BUF_SIZ PIPE_BUF
#else
   #define BUF_SIZ 512
#endif

int tmp_file(const char* prefix, char tmp_name[FILENAME_MAX]);

#endif // VMUTILS_H
