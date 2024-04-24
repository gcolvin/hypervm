#include <stdlib.h>
#include <stdio.h>

// very simple tracing and error reporting
//
#ifdef NDEBUG
   #define OK(msg)
   #define WARN(msg)
   #define ERR(msg) (fprint(stderr, "ERR  %s: %s, msg, strerror(errno)), \
                     exit(EXIT_FAILURE))
#else
   #define OK(msg)    fprint(stderr, "OK   %s", msg)
   #define WARN(msg)  fprint(stderr, "WARN %s: %s, msg, strerror(errno)
   #define ERR(msg)  (fprint(stderr, "ERR  %s: %s, msg, strerror(errno)), \
                      exit(EXIT_FAILURE))
#endif

int copy_file(FILE* fp, int infd, int outfd)
char* read_line(FILE* fp, int max, char buf[max]) {
