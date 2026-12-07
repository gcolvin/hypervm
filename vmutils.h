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

// SHA-256 (FIPS 180-4), incremental
#include <stdint.h>
typedef struct { uint32_t h[8]; uint64_t len; unsigned char buf[64]; size_t n; } sha256_t;
void sha256_init(sha256_t* c);
void sha256_update(sha256_t* c, const void* data, size_t n);
void sha256_final(sha256_t* c, unsigned char out[32]);
void sha256_hex(const unsigned char digest[32], char hex[65]);

// safe I/O
int append_file(int infd, int outfd, long max);
int append_file_hash(int infd, int outfd, long max, sha256_t* hash);   // hash may be NULL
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
